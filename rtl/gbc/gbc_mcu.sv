// gbc_mcu.sv — the console shell's controller (docs/watch1/GBC.md): a small
// RV32I CPU that runs the shell firmware (the ESP32 link, the ROM loader,
// saves, the display set-up). Not the watch's w1_cpu: this one only has to be
// small, so it is multi-cycle, has no M extension, no CSRs and no interrupts.
//
// One Wishbone classic master for code and data: FETCH (read at PC) ->
// CALC (the register file, a block RAM, answers a clock after the fetch; the
// ALU, branch and address results go into registers) -> EXEC -> MEM (loads
// and stores) -> back to FETCH. 4 clocks an instruction plus the bus's wait;
// CALC keeps the register file -> ALU -> PC path out of a single 75 MHz
// clock. Misaligned accesses are not supported (the firmware has none).
//
// SYSTEM instructions are no-ops, except a CSR write to 3FFh: tohost takes the
// value (tohost_we for a clock). The project's riscv-tests environment
// (env/riscv_test.h) reports pass and fail that way.
`default_nettype none
module gbc_mcu #(
  parameter logic [31:0] RESET_PC = 32'h0000_0000
) (
  input  logic        clk,
  input  logic        rst,
  output logic        cyc, stb, we,
  output logic [31:0] adr,
  output logic [31:0] dat_w,
  output logic [3:0]  sel,
  input  logic        ack,
  input  logic [31:0] dat_r,
  output logic        tohost_we,
  output logic [31:0] tohost
);
  typedef enum logic [1:0] {S_FETCH, S_CALC, S_EXEC, S_MEM} st_t;
  st_t st;
  logic [31:0] pc, ir;

  // register file: two copies (one read port each), written together
  logic [31:0] rf1 [32];
  logic [31:0] rf2 [32];
  logic [4:0]  ra1, ra2;
  logic [31:0] rs1_q, rs2_q;
  logic        rf_we;
  logic [4:0]  rf_wa;
  logic [31:0] rf_wd;
  always_ff @(posedge clk) begin
    if (rf_we) begin rf1[rf_wa] <= rf_wd; rf2[rf_wa] <= rf_wd; end
    rs1_q <= rf1[ra1];
    rs2_q <= rf2[ra2];
  end
  // x0 reads as zero whatever the RAM holds (writes to it are harmless)
  wire [31:0] rs1 = ir[19:15] == 5'd0 ? 32'h0 : rs1_q;
  wire [31:0] rs2 = ir[24:20] == 5'd0 ? 32'h0 : rs2_q;

  // decode
  wire [6:0]  opc = ir[6:0];
  wire [2:0]  f3  = ir[14:12];
  wire        f7b = ir[30];
  wire [31:0] imm_i = {{20{ir[31]}}, ir[31:20]};
  wire [31:0] imm_s = {{20{ir[31]}}, ir[31:25], ir[11:7]};
  wire [31:0] imm_b = {{19{ir[31]}}, ir[31], ir[7], ir[30:25], ir[11:8], 1'b0};
  wire [31:0] imm_u = {ir[31:12], 12'h000};
  wire [31:0] imm_j = {{11{ir[31]}}, ir[31], ir[19:12], ir[20], ir[30:21], 1'b0};

  // ALU for OP and OP-IMM
  logic [31:0] alu;
  always_comb begin
    logic [31:0] b;
    logic [4:0]  sh;
    b  = opc == 7'b0110011 ? rs2 : imm_i;
    sh = b[4:0];
    case (f3)
      3'd0: alu = (opc == 7'b0110011 && f7b) ? rs1 - b : rs1 + b;
      3'd1: alu = rs1 << sh;
      3'd2: alu = {31'd0, $signed(rs1) < $signed(b)};
      3'd3: alu = {31'd0, rs1 < b};
      3'd4: alu = rs1 ^ b;
      3'd5: alu = f7b ? 32'($signed(rs1) >>> sh) : rs1 >> sh;
      3'd6: alu = rs1 | b;
      default: alu = rs1 & b;
    endcase
  end

  logic take;
  always_comb
    case (f3)
      3'd0: take = rs1 == rs2;
      3'd1: take = rs1 != rs2;
      3'd4: take = $signed(rs1) < $signed(rs2);
      3'd5: take = $signed(rs1) >= $signed(rs2);
      3'd6: take = rs1 < rs2;
      3'd7: take = rs1 >= rs2;
      default: take = 1'b0;
    endcase

  wire [31:0] maddr = rs1 + (opc == 7'b0100011 ? imm_s : imm_i);
  // CALC's results
  logic [31:0] alu_q, maddr_q, rs2_k, br_q, jal_q, jalr_q, auipc_q;
  logic        take_q;
  logic [1:0]  mlo;

  // register file read addresses: from the fetched word, as it arrives
  assign ra1 = (st == S_FETCH) ? dat_r[19:15] : ir[19:15];
  assign ra2 = (st == S_FETCH) ? dat_r[24:20] : ir[24:20];

  always_ff @(posedge clk) begin
    rf_we <= 1'b0; tohost_we <= 1'b0;
    if (rst) begin
      st <= S_FETCH; pc <= RESET_PC; cyc <= 1'b0; stb <= 1'b0; we <= 1'b0;
      sel <= 4'hF; tohost <= 32'h0;
    end else case (st)
      S_FETCH: begin
        if (!cyc) begin cyc <= 1'b1; stb <= 1'b1; we <= 1'b0; sel <= 4'hF; adr <= pc; end
        else if (ack) begin cyc <= 1'b0; stb <= 1'b0; ir <= dat_r; st <= S_CALC; end
      end
      S_CALC: begin
        alu_q <= alu; take_q <= take; maddr_q <= maddr; rs2_k <= rs2;
        br_q <= pc + imm_b; jal_q <= pc + imm_j; jalr_q <= (rs1 + imm_i) & ~32'd1;
        auipc_q <= pc + imm_u;
        st <= S_EXEC;
      end
      S_EXEC: begin
        logic [31:0] pc4;
        pc4 = pc + 32'd4;
        st <= S_FETCH; pc <= pc4;
        rf_wa <= ir[11:7];
        case (opc)
          7'b0110111: begin rf_we <= 1'b1; rf_wd <= imm_u; end                       // LUI
          7'b0010111: begin rf_we <= 1'b1; rf_wd <= auipc_q; end                     // AUIPC
          7'b1101111: begin rf_we <= 1'b1; rf_wd <= pc4; pc <= jal_q; end           // JAL
          7'b1100111: begin rf_we <= 1'b1; rf_wd <= pc4; pc <= jalr_q; end          // JALR
          7'b1100011: if (take_q) pc <= br_q;                                        // branches
          7'b0010011, 7'b0110011: begin rf_we <= 1'b1; rf_wd <= alu_q; end           // OP-IMM, OP
          7'b0000011, 7'b0100011: begin                                              // loads, stores
            mlo <= maddr_q[1:0];
            cyc <= 1'b1; stb <= 1'b1; adr <= {maddr_q[31:2], 2'b00};
            we <= opc[5];
            case (f3[1:0])
              2'd0: begin sel <= 4'b0001 << maddr_q[1:0]; dat_w <= {4{rs2_k[7:0]}}; end
              2'd1: begin sel <= maddr_q[1] ? 4'b1100 : 4'b0011; dat_w <= {2{rs2_k[15:0]}}; end
              default: begin sel <= 4'hF; dat_w <= rs2_k; end
            endcase
            st <= S_MEM;
          end
          7'b1110011: if (f3 != 3'd0 && ir[31:20] == 12'h3FF) begin                 // CSR 3FFh
            tohost_we <= 1'b1; tohost <= f3[2] ? {27'd0, ir[19:15]} : rs1;
          end
          default: ;                                                                 // FENCE, others
        endcase
      end
      S_MEM: if (ack) begin
        cyc <= 1'b0; stb <= 1'b0; we <= 1'b0; st <= S_FETCH;
        if (!ir[5]) begin
          logic [31:0] w; logic [7:0] by; logic [15:0] hw;
          w  = dat_r >> {mlo, 3'b000};
          by = w[7:0]; hw = w[15:0];
          rf_we <= 1'b1;
          case (f3)
            3'd0: rf_wd <= {{24{by[7]}}, by};
            3'd1: rf_wd <= {{16{hw[15]}}, hw};
            3'd4: rf_wd <= {24'd0, by};
            3'd5: rf_wd <= {16'd0, hw};
            default: rf_wd <= dat_r;
          endcase
        end
      end
      default: st <= S_FETCH;
    endcase
  end
endmodule
`default_nettype wire
