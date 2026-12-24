#!/usr/bin/env python3
"""gen_watch1.py — the watch board's schematic, written as KiCad 9 sheets.

    python3 hw/watch1/gen/gen_watch1.py      # writes hw/watch1/*.kicad_*

The connections follow docs/watch1/PCB_PLAN.md (FPGA balls, ESP32 GPIOs,
configuration pins), POWER_PLAN.md (rails) and SYSTEM_CONTRACT.md §7 (the
ESP32-FPGA interface, I2C devices, the expander's pins, audio). Component
values come from each part's datasheet (named beside it). What is not
settled is listed in hw/watch1/README.md.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from kicad import Design, snap  # noqa: E402
import parts as p  # noqa: E402

OUT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
PAPER = {"A3": (420, 297), "A2": (594, 420), "A1": (841, 594)}

FP_R = "Resistor_SMD:R_0201_0603Metric"
FP_C = "Capacitor_SMD:C_0201_0603Metric"
FP_C0402 = "Capacitor_SMD:C_0402_1005Metric"
FP_C0603 = "Capacitor_SMD:C_0603_1608Metric"
FP_L = "Inductor_SMD:L_Cenker_CKCS201610"           # 2016, 2.2 µH class (DFE201610E)
FP_L2520 = "Inductor_SMD:L_1008_2520Metric"         # DFE252012F-2R2M
FP_TP = "TestPoint:TestPoint_Pad_D1.0mm"


class Layout:
    """ICs in rows across the sheet, passives in rows under them; every pin
    carries a label, so room is left for the labels on both sides"""

    def __init__(self, sheet):
        self.s = sheet
        self.w, self.h = PAPER[sheet.paper]
        self.x, self.y, self.row_h = 30.0, 35.0, 0.0
        self.mode = "ic"
        self.refs = {}

    def ref(self, prefix):
        n = self.s.counter.setdefault(prefix, 0) + 1
        self.s.counter[prefix] = n
        return f"{prefix}{self.s.base + n}"

    def ic(self, sym, nets, ref=None, unit=1, **kw):
        body = [b for b in sym.pins if b[0] in (0, unit)]
        xs, ys = [b[4] for b in body], [b[5] for b in body]
        lw = max([len(nets.get(b[1]) or "") for b in body if b[6] == 0] + [0]) * 1.1 + 8
        rw = max([len(nets.get(b[1]) or "") for b in body if b[6] == 180] + [0]) * 1.1 + 8
        span_x = (max(xs) - min(xs)) + lw + rw
        span_y = (max(ys) - min(ys)) + 20
        if self.x + span_x > self.w - 20:
            self.x, self.y, self.row_h = 30.0, self.y + self.row_h + 15, 0.0
        X = snap(self.x + lw - min(xs))
        Y = snap(self.y + 10 + max(ys))
        ref = ref or self.ref(sym.ref)
        self.s.place(ref, sym, X, Y, nets, unit=unit, **kw)
        self.x += span_x + 8
        self.row_h = max(self.row_h, span_y)
        return ref

    def passives(self):
        """start the passive rows under everything placed so far"""
        self.x, self.y, self.row_h = 30.0, self.y + self.row_h + 15, 0.0

    def two(self, sym, a, b, value, footprint, ref=None, dnp=False, notes=None, off_board=False, mpn=None):
        """a two-pin part standing up: pin 1 (a) on top, pin 2 (b) below"""
        lab = max(len(a), len(b)) * 1.1 + 6
        if self.x + 14 > self.w - 20:
            self.x, self.y, self.row_h = 30.0, self.y + self.row_h + 6, 0.0
        X, Y = snap(self.x + 4), snap(self.y + lab + 4)
        ref = ref or self.ref(sym.ref)
        self.s.place(ref, sym, X, Y, {"1": a, "2": b}, value=value, footprint=footprint,
                     dnp=dnp, notes=notes, off_board=off_board)
        if mpn:
            self.s.parts[-1]["mfr"], self.s.parts[-1]["mpn"] = mpn
        self.x += 15
        self.row_h = max(self.row_h, 2 * lab + 8)
        return ref

    def text(self, s):
        """a note under everything placed so far"""
        self.passives()
        self.s.text(30, self.y, s)
        self.y += 12
        if self.y > self.h - 20:
            raise SystemExit(f"{self.s.file}: no room left on {self.s.paper}")


def R(lay, a, b, v, **k):
    return lay.two(p.R, a, b, v, FP_R, **k)


def C(lay, a, v="100n", b="GND", fp=FP_C, **k):
    return lay.two(p.C, a, b, v, fp, **k)


def L(lay, a, b, v, fp=FP_L, **k):
    return lay.two(p.L, a, b, v, fp, **k)


def TP(lay, net):
    ref = lay.ref("TP")
    lay.s.place(ref, p.TP, lay.x + 4, lay.y + 10, {"1": net}, value=net, footprint=FP_TP)
    lay.x += 15 + len(net) * 0.6
    if lay.x > lay.w - 40:
        lay.x, lay.y = 30.0, lay.y + 20
    lay.row_h = max(lay.row_h, 20)
    return ref


def FLAG(lay, net):
    ref = lay.ref("#FLG")
    lay.s.place(ref, p.PWR_FLAG, lay.x + 4, lay.y + 12, {"1": net}, value="PWR_FLAG")
    lay.x += 15
    lay.row_h = max(lay.row_h, 20)


def new_sheet(d, name, file, paper, base, title):
    s = d.sheet(name, file, paper=paper, title=title)
    s.counter, s.base = {}, base
    return s, Layout(s)


# ===================================================================== power

def power(d):
    s, lay = new_sheet(d, "Power", "power.kicad_sch", "A2", 100, "Charger, battery, rails")
    lay.ic(p.BQ25180, {"A2": "VCHG", "B2": "BQ_SYS", "C2": "VBAT", "D2": "GND",
                       "B1": "I2C_SCL", "C1": "I2C_SDA", "A1": "CHG_INT_N", "D1": "CHG_TS"},
           notes="Full power-path (P128): all system rails draw from BQ_SYS so charge termination is accurate "
                 "and SHIP mode isolates the cell. Charge current (250 mA), termination, TS and watchdog are "
                 "configured over I2C at start-up (6Ah).")
    lay.ic(p.MAX17048, {"3": "VBAT", "2": "VBAT", "4": "GND", "9": "GND", "8": "I2C_SDA",
                        "7": "I2C_SCL", "5": "FG_ALRT_N", "1": "GND", "6": "GND"})
    lay.ic(p.TPS63900, {"10": "BQ_SYS", "1": "BQ_SYS", "2": "BQ_SYS", "3": "BB_CFG1", "4": "BB_CFG2",
                        "5": "BB_CFG3", "8": "GND", "11": "GND", "9": "BB_LX1", "7": "BB_LX2",
                        "6": "3V3_AO"},
           notes="3.3 V both ways: SEL high with CFG1 36.5k / CFG2 0 (table 7-2), and CFG3 16.2k for SEL low (table 7-3)")
    lay.ic(p.TPS22916, {"A2": "3V3_AO", "B2": "FPGA_PWR_EN", "B1": "GND", "A1": "3V3_SW"},
           value="TPS22916CYFPR", notes="C: quick output discharge")
    lay.ic(p.TPS6284, {"2": "BQ_SYS", "4": "FPGA_PWR_EN", "3": "FPGA_PWR_EN", "6": "GND", "1": "GND",
                       "7": "B10_SW", "8": "1V0_SW", "5": "B10_VSET"},
           value="TPS62841DLC", notes="0.8-1.55 V version: 0.95 V with VSET 2.87k (table 1), pin 1 GND, pin 3 MODE=FPGA_PWR_EN (forced-PWM when enabled for <10 mV FPGA PLL ripple)")
    lay.ic(p.TPS62840_YBG, {"B1": "BQ_SYS", "C1": "FPGA_PWR_EN", "A1": "GND", "B2": "B18_SW",
                            "A2": "1V8_SW", "C2": "GND"},
           notes="1.8 V: VSET to GND (table 1); the WCSP-6, as the SON-8 is out of stock at LCSC (2026-12-06)")
    lay.ic(p.TLV741P, {"4": "1V8_SW", "3": "1V8_SW", "2": "GND", "5": "GND", "1": "1V2_SW"},
           value="TLV74112PDQNR", notes="FPGA VDD12M; DNP if Gowin says it may stay off with MIPI unused")
    lay.ic(p.PADS3, {"1": "VBAT", "2": "GND", "3": "CHG_TS"}, value="PL471822GH 240mAh (wired)", ref="J101", no_bom=True,
           notes="3.8 V LiHV, 4.5 x 18 x 20 mm, wired; any cell within 4.5 x 18 x 22 mm with its PCM fits (fit/measure_2026-12-07.md)")
    lay.ic(p.PADS2, {"1": "VCHG", "2": "GND"}, value="CHARGE_PINS", ref="J102", no_bom=True,
           notes="the case's two magnetic charging pins")
    lay.ic(p.PADS2, {"1": "BTN_N", "2": "GND"}, value="SIDE_BUTTON", ref="J103", no_bom=True,
           notes="the case button: an Omron B3U-3000P side switch at the case pin, wired here; the expander's P1_6 (pulled up; it interrupts the ESP32 through EXP_INT_N)")

    lay.passives()
    # BQ25180 (SLUSE99C table 6-1): 1 µF on IN and on BAT, 10 µF on SYS
    C(lay, "VCHG", "1u", fp=FP_C0402, mpn=("Murata", "GRM155R61E105KA12D"))   # 25 V: the pins are exposed
    lay.two(p.TVS, "VCHG", "GND", "PESD5V0S1BL", "Diode_SMD:D_SOD-882", dnp=True,
            notes="DNP in A10 (no exposed J102 pins; avoids 5.0 V clamp leakage on BQ51003 VCHG)")
    C(lay, "VBAT", "1u", fp=FP_C0402)
    C(lay, "VBAT", "10u", fp=FP_C0603)
    C(lay, "BQ_SYS", "10u", fp=FP_C0603)
    # TPS63900 (SLVSET3D fig. 8-1, table 8-5)
    C(lay, "BQ_SYS", "10u", fp=FP_C0603)
    L(lay, "BB_LX1", "BB_LX2", "2.2u", fp=FP_L2520, notes="DFE252012F-2R2M class")
    C(lay, "3V3_AO", "22u", fp=FP_C0603)
    R(lay, "BB_CFG1", "GND", "36.5k")
    R(lay, "BB_CFG2", "GND", "0")
    R(lay, "BB_CFG3", "GND", "16.2k")
    # load switch
    C(lay, "3V3_AO", "1u", fp=FP_C0402)
    C(lay, "3V3_SW", "1u", fp=FP_C0402)
    R(lay, "FPGA_PWR_EN", "GND", "10k", notes="FPGA off from reset; also GPIO45's strap (3.3 V flash)")
    # bucks (SLVSEC6D: >=4.7 µF effective in, 2.2 µH, 10 µF out; 10 µF 10 V 0603 retains >5.5 µF at 4.5 V)
    C(lay, "BQ_SYS", "10u", fp=FP_C0603)
    L(lay, "B10_SW", "1V0_SW", "2.2u")
    C(lay, "1V0_SW", "10u", fp=FP_C0402)
    R(lay, "B10_VSET", "GND", "2.87k", notes="1 %: 0.95 V (±2 %: 0.931-0.969 V)")
    C(lay, "BQ_SYS", "10u", fp=FP_C0603)
    L(lay, "B18_SW", "1V8_SW", "2.2u")
    C(lay, "1V8_SW", "10u", fp=FP_C0402)
    # LDOs
    C(lay, "1V8_SW", "1u", fp=FP_C0402)
    C(lay, "1V2_SW", "1u", fp=FP_C0402)
    # fuel gauge
    C(lay, "VBAT", "100n")
    # BQ25180 TS/MR: the cell's 10k NTC on J101's third pad; this resistor
    # stands in for it only with a cell that has none (SLUSE99C 8.3.13.1)
    R(lay, "CHG_TS", "GND", "10k", dnp=True,
      notes="TS/MR: fitted only for a cell without an NTC (the cell's 10k NTC is on J101.3)")
    # bulk caps (P129): keep total BQ_SYS <= 85 uF (< 100 uF BQ25180 C_SYS max), put 2x47 uF on VBAT for bursts
    C(lay, "BQ_SYS", "22u", fp=FP_C0603,
      notes="bulk on BQ_SYS (total BQ_SYS = 83.1 uF nominal, safely below 100 uF BQ25180 C_SYS max)")
    for _ in range(2):
        C(lay, "VBAT", "47u", fp=FP_C0603, mpn=("Samsung", "CL10A476MQ8NRNC"),
          notes="bulk on VBAT for short FPGA/radio/haptic/audio current peaks (6.3 V X5R)")
    lay.passives()
    for net in ("VCHG", "VBAT", "GND", "BQ_SYS", "3V3_AO", "3V3_SW", "1V0_SW", "1V8_SW", "1V2_SW"):
        FLAG(lay, net)
    for net in ("VBAT", "3V3_AO", "GND", "3V3_SW", "1V0_SW", "1V8_SW", "1V2_SW"):
        TP(lay, net)
    lay.text("Rails: POWER_PLAN.md. The FPGA domain (3V3_SW, 1V0_SW, 1V8_SW, 1V2_SW) is on while "
             "FPGA_PWR_EN (ESP32 GPIO45) is high.\n1V0_SW is sized with margin (750 mA) until the "
             "FPGA's draw is measured on the devkit (BATTERY.md).")


# ===================================================================== ESP32

def esp32(d):
    s, lay = new_sheet(d, "ESP32", "esp32.kicad_sch", "A3", 200, "ESP32-S3-PICO-1")
    lay.ic(p.ESP32, {
        "2": "3V3_AO", "3": "3V3_AO", "20": "3V3_AO", "46": "3V3_AO", "55": "3V3_AO",
        "56": "3V3_AO", "29": "ESP_VDD_SPI", "4": "ESP_EN", "1": "ESP_RF", "57": "GND",
        "21": "XTAL32_P", "22": "XTAL32_N",
        "5": "LCD_CS_N", "6": "I2C_SDA", "7": "I2C_SCL", "8": "IMU_INT1", "9": "TOUCH_INT",
        "10": "EXP_INT_N", "11": "FPGA_RECONFIG_N", "12": "FPGA_DONE", "13": "LINK_TX",
        "14": "LINK_RX", "15": "ESP_NAND_CS_N", "16": "ESP_SPI2_MOSI", "17": "ESP_SPI2_SCLK",
        "18": "SPI2_MISO", "19": "FPGA_SSPI_CS_N",
        "23": "I2S_BCLK", "24": "I2S_WS", "25": "USB_DN", "26": "USB_DP", "27": "I2S_DIN",
        "43": "LCD_CLK", "44": "LCD_D0", "45": "LCD_D1", "47": "LCD_D2", "48": "LCD_D3",
        "49": "UART0_TX", "50": "UART0_RX", "51": "FPGA_PWR_EN", "52": "I2S_DOUT",
        "37": "LCD_TE", "36": "EXP_RST_N"},
        notes="GPIOs: PCB_PLAN.md 'The ESP32-S3-PICO-1's pins' (P128: GPIO48 drives EXP_RST_N)")
    lay.ic(p.XTAL, {"1": "XTAL32_P", "2": "XTAL32_N"}, value="7RC32768F09UC 32.768kHz 9pF",
           footprint="Crystal:Crystal_SMD_2012-2Pin_2.0x1.2mm",
           notes="SJK 7RC, CL 9 pF, ESR 90k max: 15 pF each side with ~1.5 pF stray. Was the Epson "
                 "FC-12M 7 pF (10 pF caps), out of stock at LCSC (2026-12-06)")
    lay.ic(p.PADS2, {"1": "ESP_ANT", "2": "GND"}, value="ANT_COAX (50R)", ref="AE201", no_bom=True,
           notes="50 ohm micro-coax feed to Taoglas FXP75/FXP74 FPC antenna: pad 1 core (ESP_ANT), pad 2 adjacent GND shield")
    lay.passives()
    # supply (datasheet fig. 5-1: 22 µF + 0.1 µF at VDD3P3, 0.1 µF per supply pin)
    C(lay, "3V3_AO", "22u", fp=FP_C0603)
    for _ in range(4):
        C(lay, "3V3_AO", "100n")
    C(lay, "ESP_VDD_SPI", "1u", fp=FP_C0402)
    R(lay, "3V3_AO", "ESP_EN", "10k")
    C(lay, "ESP_EN", "1u", fp=FP_C0402, notes="CHIP_PU delay (fig. 5-1)")
    C(lay, "XTAL32_P", "15p")
    C(lay, "XTAL32_N", "15p")
    # RF: pi network, values from the antenna's matching (fig. 5-1 leaves them TBD)
    C(lay, "ESP_RF", "DNP (match)", dnp=True, notes="shunt, fitted only if the VNA match asks for it")
    L(lay, "ESP_RF", "ESP_ANT", "0R", fp="Inductor_SMD:L_0201_0603Metric",
      notes="0 ohm jumper until matched; an 0201 RF inductor if the match needs one")
    C(lay, "ESP_ANT", "DNP (match)", dnp=True, notes="shunt, fitted only if the VNA match asks for it")
    # straps and shared-bus series resistors (contract §7.2: 33 Ω at each driver)
    R(lay, "3V3_AO", "LCD_CS_N", "10k", notes="GPIO0 strap high: SPI boot")
    R(lay, "ESP_SPI2_SCLK", "SPI2_SCLK", "33")
    R(lay, "ESP_SPI2_MOSI", "SPI2_MOSI", "33")
    R(lay, "ESP_NAND_CS_N", "NAND_CS_N", "33")
    lay.passives()
    for net in ("USB_DN", "USB_DP", "UART0_TX", "UART0_RX", "ESP_EN", "LCD_CS_N", "EXP_RST_N"):
        TP(lay, net)
    lay.text("Test pads: USB (flashing, console), UART0 (boot log), EN, and GPIO0 (hold low at "
             "reset for download mode).\nGPIO26 and 33-37 are the N8R8's octal PSRAM inside the package.")


# ===================================================================== FPGA

def fpga(d):
    s, lay = new_sheet(d, "FPGA", "fpga.kicad_sch", "A2", 300, "GW5A-LV25MG121")
    u = p.FPGA_UNITS

    def unit(n, used):
        nets = {b[1]: None for b in p.FPGA.pins if b[0] == n and b[3] != "no_connect"}
        nets.update(used)
        lay.ic(p.FPGA, nets, ref="U301", unit=n)

    unit(u["bank0_1"], {"H5": "FPGA_DISP_SCLK", "J5": "FPGA_DISP_CS_N",
                        "G7": "FPGA_DISP_D0", "L5": "FPGA_DISP_D1", "H7": "FPGA_DISP_D2",
                        "H8": "FPGA_DISP_D3", "F5": "FPGA_DISP_TE"})
    unit(u["bank2_3"], {"L2": "FPGA_NAND_SCK", "L1": "FPGA_NAND_CS_N", "K1": "FPGA_NAND_IO0",
                        "K2": "FPGA_NAND_IO1", "J4": "NAND_IO2", "K4": "NAND_IO3",
                        "G1": "LINK_RX", "G2": "LINK_TX", "J1": "FPGA_UART0_TX",
                        # the clock on an edge ball (2026-12-06): F7, in the BGA's middle,
                        # could not escape the via field to the oscillator
                        "L4": "OSC_25M",
                        "J2": "FPGA_UART0_RX"})
    unit(u["config"], {"A2": "FPGA_SO", "A3": "SPI2_MOSI", "B1": "FPGA_SSPI_CS_N",
                       "C1": "SPI2_SCLK", "D1": "FPGA_CLKHOLD_N", "E2": "FPGA_WPN",
                       "D8": "FPGA_RECONFIG_N", "D7": "FPGA_DONE", "E8": "FPGA_READY"})
    unit(u["bank6_7"], {"G11": "PS_DQ0", "G10": "PS_DQ1", "K11": "PS_DQ2", "L11": "PS_DQ3",
                        "L10": "PS_DQ4", "K10": "PS_DQ5", "L7": "PS_DQ6", "L8": "PS_DQ7",
                        "K7": "PS_DQS", "J7": "PS_CK", "H11": "PS_CE_N"})
    pw = {}
    for b in p.FPGA.pins:
        if b[0] != u["power"] or b[3] == "no_connect":
            continue
        nm = b[2]
        pw[b[1]] = ("1V0_SW" if nm in ("VCC", "VDDAM", "VDDDM") else
                    "3V3_SW" if nm in ("VCCX_VDDXM", "VCCIO0_1", "VCCIO2_3", "VCCIO4", "VCCIO5_10") else
                    "1V8_SW" if nm in ("VCCLDO", "VCCIO6_7") else
                    "1V2_SW" if nm == "VDD12M" else "GND")
    lay.ic(p.FPGA, pw, ref="U301", unit=u["power"])
    lay.ic(p.FPGA, {}, ref="U301", unit=u["mipi"])
    lay.ic(p.OSC, {"1": "3V3_SW", "4": "3V3_SW", "2": "GND", "3": "OSC_25M"}, value="SiT8008 25MHz 3.3V 2016",
           footprint="Oscillator:Oscillator_SMD_SiT_PQFN-4Pin_2.0x1.6mm",
           notes="SiT8008BC-73-33E (LCSC stock; the SiT1602 had none, 2026-12-06): pin 1 OE, 2 GND, 3 OUT, 4 VDD")
    lay.passives()
    # decoupling (one per supply ball, a bulk per rail)
    C(lay, "1V0_SW", "10u", fp=FP_C0402)
    for _ in range(5):              # one per 1V0 ball: E9, F4, F8, C8, D9
        C(lay, "1V0_SW", "100n")
    C(lay, "3V3_SW", "4.7u", fp=FP_C0402)
    for _ in range(8):
        C(lay, "3V3_SW", "100n")
    C(lay, "1V8_SW", "1u", fp=FP_C0402)
    for _ in range(2):
        C(lay, "1V8_SW", "100n")
    C(lay, "1V2_SW", "100n")
    C(lay, "3V3_SW", "100n", notes="oscillator")
    # configuration (PCB_PLAN.md, UG704)
    for net in ("SPI2_SCLK", "FPGA_SSPI_CS_N", "FPGA_CLKHOLD_N", "FPGA_WPN", "FPGA_RECONFIG_N"):
        R(lay, "3V3_SW", net, "4.7k")
    R(lay, "FPGA_DONE", "GND", "1M", notes="weak: DONE has an internal pull-up")
    # 33 Ω at the FPGA's drivers on the shared NAND / SSPI bus (contract §7.2)
    R(lay, "FPGA_NAND_SCK", "SPI2_SCLK", "33")
    R(lay, "FPGA_NAND_CS_N", "NAND_CS_N", "33")
    R(lay, "FPGA_NAND_IO0", "SPI2_MOSI", "33")
    R(lay, "FPGA_NAND_IO1", "SPI2_MISO", "33")
    R(lay, "FPGA_SO", "SPI2_MISO", "33")
    lay.passives()
    for net in ("SPI2_SCLK", "FPGA_SSPI_CS_N", "SPI2_MOSI", "FPGA_SO", "FPGA_DONE",
                "FPGA_RECONFIG_N", "FPGA_READY", "FPGA_UART0_TX", "FPGA_UART0_RX"):
        TP(lay, net)
    lay.text("JTAG on the configuration balls: TCK = C1 (SPI2_SCLK), TMS = B1 (FPGA_SSPI_CS_N), "
             "TDI = A3 (SPI2_MOSI), TDO = A2 (FPGA_SO).\nSSPI_WPN (E2) has only its pull-up: the "
             "devkit's module showed SSPI needs it high (BRINGUP.md step 10). MSPI pins stay open.")


# ===================================================================== memory

def memory(d):
    s, lay = new_sheet(d, "Memory", "memory.kicad_sch", "A3", 400, "PSRAM and NAND")
    nets = {"D1": "1V8_SW", "E4": "1V8_SW", "C1": "GND", "E5": "GND", "B2": "PS_CK",
            "A3": "PS_CE_N", "C3": "PS_DQS"}
    nets.update({b: f"PS_DQ{i}" for i, b in enumerate(("D3", "D2", "C4", "D4", "D5", "E3", "E2", "E1"))})
    lay.ic(p.APS512, nets)
    lay.ic(p.XT26G08D, {"8": "3V3_SW", "4": "GND", "9": "GND", "6": "SPI2_SCLK",
                        "1": "NAND_CS_N", "5": "SPI2_MOSI", "2": "SPI2_MISO", "3": "NAND_IO2",
                        "7": "NAND_IO3"},
           value="W25N04KVZEIR", notes="Winbond 4 Gbit (512 MB) SPI NAND, WSON-8 8 x 6: the XT26G08D's package and pins at $15 instead of $40 (LCSC, 2026-12-06)")
    lay.passives()
    C(lay, "1V8_SW", "1u", fp=FP_C0402)
    C(lay, "1V8_SW", "100n")
    C(lay, "1V8_SW", "100n")
    R(lay, "1V8_SW", "PS_CE_N", "10k")
    C(lay, "3V3_SW", "1u", fp=FP_C0402)
    C(lay, "3V3_SW", "100n")
    for net in ("NAND_CS_N", "NAND_IO2", "NAND_IO3"):
        R(lay, "3V3_SW", net, "10k")


# ===================================================================== display

def display(d):
    s, lay = new_sheet(d, "Display", "display.kicad_sch", "A3", 500, "AMOLED, touch and bus switch")
    fpc = {"1": "GND", "7": "GND", "12": "GND", "22": "GND", "25": "GND", "28": "GND", "31": "GND",
           "2": "TOUCH_INT", "3": "TOUCH_RST_N", "4": "I2C_SDA", "5": "I2C_SCL", "6": "3V3_AO",
           "8": "3V3_AO", "9": "3V3_AO", "10": "BQ_SYS", "11": "LCD_VCI_EN", "13": None,
           "14": "LCD_RST_N", "15": "LCD_CS_N", "16": "LCD_D0", "17": "LCD_D1", "18": "LCD_CLK",
           "19": "LCD_D3", "20": "LCD_D2", "21": "LCD_TE"}
    # the MIPI lanes are unused: the maker's QSPI diagram ties pins 23-31 to
    # ground (2026-12-07 audit: they were left open)
    fpc.update({k: "GND" for k in ("23", "24", "26", "27", "29", "30")})
    lay.ic(p.DISPLAY_FPC, fpc, ref="J501")
    sw = {"19": "DISP_OE_N", "20": "3V3_AO", "10": "GND", "21": "GND"}
    for i, (a, b) in enumerate([("FPGA_DISP_SCLK", "LCD_CLK"), ("FPGA_DISP_CS_N", "LCD_CS_N"),
                                ("FPGA_DISP_D0", "LCD_D0"), ("FPGA_DISP_D1", "LCD_D1"),
                                ("FPGA_DISP_D2", "LCD_D2"), ("FPGA_DISP_D3", "LCD_D3"),
                                ("FPGA_DISP_TE", "LCD_TE"), (None, None)], 1):
        sw[str(i + 1)] = a
        sw[str(19 - i)] = b
    lay.ic(p.CBTLV3245, sw, value="SN74CB3Q3245RGYR",
           notes="closed only while the FPGA is powered (contract §7.3, D-10). SN74CB3Q3245: the CBTLV3245's "
                 "RGY pinout (table 3-1) and 3.3 V supply, stocked at LCSC (2026-12-06)")
    lay.ic(p.INV, {"2": "FPGA_PWR_EN", "5": "3V3_AO", "3": "GND", "4": "DISP_OE_N"},
           value="74LVC1G04", footprint="Package_TO_SOT_SMD:SOT-353_SC-70-5")
    lay.passives()
    C(lay, "BQ_SYS", "10u", fp=FP_C0603)
    C(lay, "3V3_AO", "1u", fp=FP_C0402)
    C(lay, "3V3_AO", "100n")
    C(lay, "3V3_AO", "100n")
    C(lay, "3V3_AO", "100n")
    C(lay, "3V3_AO", "100n")
    R(lay, "LCD_RST_N", "GND", "100k", notes="panel held in reset until the expander drives it")
    R(lay, "TOUCH_RST_N", "GND", "100k")
    R(lay, "LCD_VCI_EN", "GND", "100k", notes="panel supply off until enabled")
    lay.text("FPC pins: Tailor Pixels TOH143XRT-01CG2 'Module Interface'. QSPI: SDI = D0, DCX = D1, "
             "D(0) = D2, D(1) = D3. MIPI pins unused, grounded as the maker's QSPI diagram shows.")


# ===================================================================== sensors, audio, haptics

def sensors(d):
    s, lay = new_sheet(d, "Sensors", "sensors.kicad_sch", "A3", 600,
                       "I2C devices, expander, haptics, audio")
    lay.ic(p.TCA6416A, {"21": "3V3_AO", "23": "3V3_AO", "9": "GND", "20": "I2C_SDA",
                        "19": "I2C_SCL", "22": "EXP_INT_N", "24": "EXP_RST_N", "18": "GND", "25": "GND",
                        "1": "LCD_RST_N", "2": "TOUCH_RST_N", "3": "PPG_INT_N", "4": "HALL_INT_N",
                        "5": "CHG_INT_N", "6": None, "7": "FG_ALRT_N", "8": "MAG_DRDY",
                        "10": "TEMP_INT_N", "11": "AMP_EN", "12": "LCD_VCI_EN", "13": "PPG_LDO_EN",
                        "14": "HAPTIC_EN", "15": None, "16": "BTN_N", "17": None},
           notes="address 20h; P0_6 is the fuel gauge's alert (no barometer is fitted), P1_2 the panel supply, P1_3 the PPG module's LDO, P1_4 the haptic driver, P1_6 the button (5 V tolerant)")
    lay.ic(p.LSM6DSO, {"8": "3V3_AO", "5": "3V3_AO", "6": "GND", "7": "GND", "14": "I2C_SDA",
                       "13": "I2C_SCL", "1": "3V3_AO", "12": "3V3_AO", "4": "IMU_INT1",
                       "9": None, "2": "GND", "3": "GND", "10": None, "11": None},
           notes="SA0 high: 6Bh; CS high: I2C")
    lay.ic(p.TMAG5273, {"4": "3V3_AO", "2": "GND", "3": "GND", "6": "I2C_SDA", "1": "I2C_SCL",
                        "5": "HALL_INT_N"}, ref="U603", dnp=False,
           notes="crown angle; A1 version: 35h. Fitted 2026-12-19 for the A10 turning crown (diametric magnet on the axle); it was left out for the Zeblaze case's push plunger (2026-12-07)")
    lay.ic(p.BMM150, {"B4": "I2C_SDA", "C1": "GND", "A3": "I2C_SCL", "A5": "3V3_AO",
                      "B2": "3V3_AO", "E5": "3V3_AO", "C5": "GND", "D4": "MAG_DRDY", "D2": None,
                      "A1": "3V3_AO"}, ref="U606",
           notes="compass (rev 1.31: fitted), at 1 o'clock, away from the LRA (3 o'clock) and the magnets; hard-iron offsets are calibrated out in firmware")
    lay.ic(p.DRV2605L, {"3": "I2C_SDA", "2": "I2C_SCL", "4": "GND", "5": "HAPTIC_EN",
                        "6": "BQ_SYS", "10": "BQ_SYS", "8": "GND", "7": "LRA_P", "9": "LRA_N",
                        "1": "DRV_REG"}, ref="U607", value="DRV2605LDGSR",
           notes="P129: VDD on BQ_SYS (keeps 250 mA LRA peaks off 400 mA 3V3_AO; DRV2605L VIH=1.3 V min is 3.3 V I2C safe)")
    lay.ic(p.FLEX_SOCKET, FLEX_NETS, ref="J603")
    lay.ic(p.PADS2, {"1": "LRA_P", "2": "LRA_N"}, value="LRA 0625 (wired)", ref="J601", no_bom=True,
           notes="6 × 2.5 mm coin LRA (VG0625002U), glued to carrier floor at (-9.5, -12.0)")
    lay.ic(p.MAX98357A, {"1": "I2S_DOUT", "16": "I2S_BCLK", "14": "I2S_WS", "4": "AMP_SD",
                         "2": "AMP_GAIN", "3": "GND", "7": "BQ_SYS", "17": "GND", "9": "SPK_P",
                         "10": "SPK_N"}, ref="U608", value="MAX98357AETE+T",
           notes="P129: VDD on BQ_SYS, SD_MODE 36.5k series against internal 100k pulldown (~2.4 V left mono), GAIN_SLOT 100k to BQ_SYS (3 dB)")
    lay.ic(p.PADS2, {"1": "SPK_P", "2": "SPK_N"}, value="SP-1308 (wired)", ref="J602", no_bom=True,
           notes="Soberton SP-1308 13 x 8 x 2.5 mm 6 ohm micro-speaker in A10 acoustic cavity")
    lay.passives()
    R(lay, "3V3_AO", "I2C_SDA", "2.2k")
    R(lay, "3V3_AO", "I2C_SCL", "2.2k")
    R(lay, "3V3_AO", "EXP_RST_N", "10k")
    R(lay, "3V3_AO", "EXP_INT_N", "10k")
    for net in ("PPG_INT_N", "HALL_INT_N", "CHG_INT_N", "FG_ALRT_N", "TEMP_INT_N"):
        R(lay, "3V3_AO", net, "100k")
    R(lay, "HAPTIC_EN", "GND", "100k")
    R(lay, "AMP_SD", "GND", "100k", dnp=True, notes="DNP in P129: MAX98357A has internal 100k pulldown on SD_MODE")
    R(lay, "I2S_DIN", "GND", "100k")
    C(lay, "3V3_AO", "100n")       # expander
    C(lay, "3V3_AO", "100n")       # IMU VDD
    C(lay, "3V3_AO", "100n")       # IMU VDDIO
    C(lay, "3V3_AO", "100n")       # hall
    R(lay, "PPG_LDO_EN", "GND", "100k", notes="PPG module off from reset")
    C(lay, "3V3_AO", "100n")     # compass (fitted with it, rev 1.31)
    C(lay, "BQ_SYS", "1u", fp=FP_C0402)    # haptic driver (P129: BQ_SYS, 10 V 0402)
    C(lay, "DRV_REG", "1u", fp=FP_C0402)
    C(lay, "BQ_SYS", "10u", fp=FP_C0603)   # amplifier (P128: BQ_SYS, 10 V 0603)
    C(lay, "BQ_SYS", "100n")
    R(lay, "3V3_AO", "BTN_N", "100k", notes="the case button's pull-up (the TCA6416A has none): 33 uA while pressed")
    R(lay, "AMP_EN", "AMP_SD", "36.5k", notes="P129: SD_MODE series into internal 100k pulldown (~2.4 V left mono, safe below VDD+0.3 V AMR)")
    R(lay, "AMP_GAIN", "BQ_SYS", "100k", notes="GAIN_SLOT 100k to BQ_SYS: 3 dB max gain, protects SP-1308")


# ===================================================================== back flex

# the back flex's 12 contacts (J603 on the main board, J701 on the flex)
FLEX_NETS = {"1": "GND", "2": "3V3_AO", "3": "I2C_SDA", "4": "I2C_SCL", "5": "PPG_INT_N",
             "6": "TEMP_INT_N", "7": "PPG_LDO_EN", "8": "GND", "9": "I2S_BCLK", "10": "I2S_WS",
             "11": "I2S_DIN", "12": "GND"}

def backflex(d):
    s, lay = new_sheet(d, "Back flex", "backflex.kicad_sch", "A3", 700,
                       "Back flex: heart rate, skin temperature and the two microphones")
    s.on_board = False
    lay.ic(p.FLEX_TAIL, FLEX_NETS, ref="J701", no_bom=True)
    lay.ic(p.MAXM86161, {"5": "3V3_AO", "3": "PPG_LDO_EN", "4": "PPG_VLDO", "12": "PPG_VREF",
                         "9": "GND", "10": "GND", "11": "GND", "1": "I2C_SDA", "2": "I2C_SCL",
                         "14": "PPG_INT_N", "13": None},
           ref="U701", notes="62h; VLED 3.0-5.5 V, I2C VIH 1.4 V (fine at 3.3 V); back layer, under the caseback window")
    lay.ic(p.MAX30208, {"1": "3V3_AO", "2": "3V3_AO", "3": "3V3_AO", "4": "GND", "5": "GND",
                        "6": "GND", "8": "I2C_SDA", "9": "I2C_SCL", "10": "TEMP_INT_N", "7": "GND"},
           ref="U702", notes="GPIO1 low: 51h at power-up (GPIO0 pulled up), 50h once GPIO0 is set to INTB (table 3)")
    lay.ic(p.ICS43434, {"2": "GND", "5": "3V3_AO", "3": "GND", "1": "I2S_WS", "4": "I2S_BCLK",
                        "6": "I2S_DIN"}, ref="U703", notes="left slot; over the shell's port at 10-11 o'clock (beside the speaker), through a hole in the flex")
    lay.ic(p.ICS43434, {"2": "3V3_AO", "5": "3V3_AO", "3": "GND", "1": "I2S_WS", "4": "I2S_BCLK",
                        "6": "I2S_DIN"}, ref="U704", notes="right slot; over the shell's port at 4 o'clock (below the button), through a hole in the flex")
    lay.passives()
    C(lay, "3V3_AO", "10u", fp=FP_C0402, notes="VLED (datasheet: 10 µF to PGND)")
    C(lay, "PPG_VLDO", "1u", fp=FP_C0402)
    C(lay, "PPG_VREF", "1u", fp=FP_C0402)
    C(lay, "3V3_AO", "100n", notes="MAX30208 VDD")
    C(lay, "3V3_AO", "100n", notes="left microphone")
    C(lay, "3V3_AO", "100n", notes="right microphone")
    FLAG(lay, "3V3_AO")             # power arrives through the tail: these two flags
    FLAG(lay, "GND")                # go only in the flex's own project
    s.standalone_only = s.parts[-2:]
    del s.parts[-2:]
    lay.text("A separate flex board, not in watch1.kicad_pcb. The MAXM86161A's optics face the "
             "caseback window; the MAX30208 sits beside it on the skin side. The microphones are bottom-ported: each over a hole in the flex, sealed to the shell's port with a gasket.\nIts tail plugs into J603 "
             "on the main board's battery side, running past the battery's edge.")


# ===================================================================== order numbers

# what JLCPCB's assembly matches the BOM against: the maker's part number.
# Capacitors: Murata, X5R/C0G, rated above their rail (VBAT ≤ 4.35 V on
# 6.3 V parts, VCHG on 25 V). Resistors: Yageo RC0201, 1 % (the TPS63900's
# and TPS62841's set resistors need 1 %).
CAPS = {
    ("100n", FP_C): "GRM033R61A104KE15D",        # 0201 X5R 10 V
    ("10p", FP_C): "GRM0335C1H100JA01D",         # 0201 C0G 50 V
    ("15p", FP_C): "GRM0335C1H150JA01D",         # 0201 C0G 50 V
    ("1u", FP_C0402): "GRM155R61A105KE15D",      # 0402 X5R 10 V
    ("4.7u", FP_C0402): "GRM155R60J475ME47D",    # 0402 X5R 6.3 V
    ("10u", FP_C0402): "GRM155R60J106ME15D",     # 0402 X5R 6.3 V
    ("10u", FP_C0603): "GRM188R61A106KE69D",     # 0603 X5R 10 V
    ("22u", FP_C0603): "GRM188R60J226MEA0D",     # 0603 X5R 6.3 V
}
INDUCTORS = {FP_L: "DFE201610E-2R2M=P2", FP_L2520: "DFE252012F-2R2M=P2"}
PARTS = {   # value: (maker, part number)
    "BQ25180YBGR": ("Texas Instruments", "BQ25180YBGR"),
    "TPS62840YBGR": ("Texas Instruments", "TPS62840YBGR"),
    "SN74CB3Q3245RGYR": ("Texas Instruments", "SN74CB3Q3245RGYR"),
    "MAX17048G+T10": ("Analog Devices", "MAX17048G+T10"),
    "TPS63900DSKR": ("Texas Instruments", "TPS63900DSKR"),
    "TPS22916CYFPR": ("Texas Instruments", "TPS22916CYFPT"),   # the small reel: LCSC has these (2026-12-06)
    "TPS62841DLC": ("Texas Instruments", "TPS62841DLCR"),
    "TPS62840DLC": ("Texas Instruments", "TPS62840DLCR"),
    "TLV74112PDQNR": ("Texas Instruments", "TLV74112PDQNR"),
    "ESP32-S3-PICO-1-N8R8": ("Espressif", "ESP32-S3-PICO-1-N8R8"),
    "2450AT18A100": ("Johanson Technology", "2450AT18A100E"),
    "7RC32768F09UC 32.768kHz 9pF": ("SJK", "7RC32768F09UC"),
    "GW5A-LV25MG121NC1/I0": ("Gowin", "GW5A-LV25MG121NC1/I0"),
    "SiT8008 25MHz 3.3V 2016": ("SiTime", "SIT8008BC-73-33E-25.000000"),
    "APS512XXN-OBR-BG": ("AP Memory", "APS512XXN-OBR-BG"),
    "W25N04KVZEIR": ("Winbond", "W25N04KVZEIR"),
    "SN74CBTLV3245ARGYR": ("Texas Instruments", "SN74CBTLV3245ARGYR"),
    "74LVC1G04": ("Texas Instruments", "SN74LVC1G04DCKR"),
    "TCA6416ARTWR": ("Texas Instruments", "TCA6416ARTWR"),
    "LSM6DSV16XTR": ("STMicroelectronics", "LSM6DSV16XTR"),
    "TMAG5273A1QDBVR": ("Texas Instruments", "TMAG5273A1QDBVR"),
    "BMM150": ("Bosch", "BMM150"),
    "DRV2605LDGSR": ("Texas Instruments", "DRV2605LDGSR"),
    "MAX98357AETE+T": ("Analog Devices", "MAX98357AETE+T"),
    "FH34SRJ-12S-0.5SH(50)": ("Hirose", "FH34SRJ-12S-0.5SH(50)"),
    "OK-F302-31115": ("OCN", "OK-F302-31115"),
    "MAXM86161AEFD+": ("Analog Devices", "MAXM86161AEFD+T"),
    "MAX30208CLB+": ("Analog Devices", "MAX30208CLB+T"),
    "ICS-43434": ("TDK InvenSense", "ICS-43434"),
    "PESD5V0S1BL": ("Nexperia", "PESD5V0S1BL,315"),
}


def yageo(v):
    """Yageo RC0201 1 % part number for a value like 4.7k, 33, 1M, 0"""
    if v in ("0", "0R"):
        return "RC0201JR-070RL"
    unit = {"k": "K", "M": "M"}.get(v[-1], "R")
    num = v[:-1] if v[-1] in "kM" else v
    code = num.replace(".", unit) if "." in num else num + unit
    return f"RC0201FR-07{code}L"


def order_numbers(d):
    missing = []
    for s in d.sheets:
        for part in s.parts + s.standalone_only:
            ref = part["ref"]
            if ref.startswith(("#", "TP")) or part["no_bom"] or part["mpn"]:
                continue
            m = re.search(r'\(property "Value" "([^"]*)"', part["sym"].text)
            value = part["value"] or (m.group(1) if m else "")
            fp = part["footprint"]
            if ref.startswith("C") and not part["dnp"]:
                hit = CAPS.get((value, fp)) and ("Murata", CAPS[(value, fp)])
            elif ref.startswith("R") or (ref.startswith("L") and value == "0R"):
                hit = ("Yageo", yageo(value))
            elif ref.startswith("L"):
                hit = ("Murata", INDUCTORS[fp])
            else:
                hit = PARTS.get(value)
            if hit:
                part["mfr"], part["mpn"] = hit
            elif not part["dnp"]:
                missing.append(f"{ref} {value}")
    if missing:
        raise SystemExit("no part number for: " + ", ".join(missing))


def main():
    d = Design("Watch 1 main board")
    power(d)
    esp32(d)
    fpga(d)
    memory(d)
    display(d)
    sensors(d)
    backflex(d)
    order_numbers(d)
    errors, nets = d.check()
    if errors:
        print("\n".join(errors))
        sys.exit(1)
    d.write(OUT)
    flex = [s for s in d.sheets if s.file == "backflex.kicad_sch"][0]
    d.write_standalone(flex, os.path.join(OUT, "backflex"), "backflex",
                       "Watch 1 back flex: heart rate, skin temperature, microphones")
    print(f"{sum(len(s.parts) for s in d.sheets)} placed units, {len(nets)} nets -> {OUT}")


if __name__ == "__main__":
    main()
