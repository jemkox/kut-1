"""parts.py — the watch board's symbols (watch1 schematic generator).

Pin numbers come from each maker's pin table; the APS512XXN's from its
maker's CAD model.
"""
import csv
import os

from kicad import box, from_kicad

HERE = os.path.dirname(os.path.abspath(__file__))
UNVERIFIED = "PIN NUMBERS UNVERIFIED: check against the datasheet before footprints"

# passives and parts KiCad's own libraries have
R = from_kicad("Device", "R", "R")
C = from_kicad("Device", "C", "C")
L = from_kicad("Device", "L", "L")
XTAL = from_kicad("Device", "Crystal", "Y")
PWR_FLAG = from_kicad("power", "PWR_FLAG", "#FLG")
TP = from_kicad("Connector", "TestPoint", "TP")
ANT = from_kicad("Device", "Antenna_Chip", "AE")
TVS = from_kicad("Device", "D_TVS", "D")
DRV2605L = from_kicad("Driver_Haptic", "DRV2605LDGS")
MAX98357A = from_kicad("Audio", "MAX98357A")
INV = from_kicad("74xGxx", "74LVC1G04")
BMM150 = from_kicad("Sensor_Magnetic", "BMM150")
OSC = from_kicad("Oscillator", "ASE-xxxMHz", "X")


def P(num, name, t="b"):
    return (str(num), name, t)


# ESP32-S3-PICO-1 datasheet v1.2, table 2-1 (LGA-56 + ground pad 57)
ESP32 = box("ESP32-S3-PICO-1", [(
    [P(2, "VDD3P3", "w"), P(3, "VDD3P3", "w"), P(20, "VDD3P3_RTC", "w"), P(46, "VDD3P3_CPU", "w"),
     P(55, "VDDA", "w"), P(56, "VDDA", "w"), P(29, "VDD_SPI", "x"), None,
     P(4, "CHIP_PU", "i"), P(1, "LNA_IN", "x"), None,
     P(21, "XTAL_32K_P/IO15", "x"), P(22, "XTAL_32K_N/IO16", "x"), None,
     P(5, "IO0"), P(6, "IO1"), P(7, "IO2"), P(8, "IO3"), P(9, "IO4"), P(10, "IO5"),
     P(11, "IO6"), P(12, "IO7"), P(13, "IO8"), P(14, "IO9"), P(15, "IO10"),
     P(16, "IO11"), P(17, "IO12"), P(18, "IO13"), P(19, "IO14"), None, P(57, "GND", "w")],
    [P(23, "IO17"), P(24, "IO18"), P(25, "IO19/USB_D-"), P(26, "IO20/USB_D+"), P(27, "IO21"),
     P(43, "IO38"), P(44, "MTCK/IO39"), P(45, "MTDO/IO40"), P(47, "MTDI/IO41"), P(48, "MTMS/IO42"),
     P(49, "U0TXD/IO43"), P(50, "U0RXD/IO44"), P(51, "IO45"), P(52, "IO46"),
     P(37, "SPICLK_P/IO47"), P(36, "SPICLK_N/IO48"), None,
     P(28, "SPICS1/IO26 (PSRAM)", "n"), P(38, "IO33 (PSRAM)", "n"), P(39, "IO34 (PSRAM)", "n"),
     P(40, "IO35 (PSRAM)", "n"), P(41, "IO36 (PSRAM)", "n"), P(42, "IO37 (PSRAM)", "n"), None,
     P(30, "NC", "n"), P(31, "NC", "n"), P(32, "NC", "n"), P(33, "NC", "n"), P(34, "NC", "n"),
     P(35, "NC", "n"), P(53, "NC", "n"), P(54, "NC", "n")])],
    value="ESP32-S3-PICO-1-N8R8", footprint="watch1:ESP32-S3-PICO-1_LGA56_7x7mm_P0.4mm",
    datasheet="https://documentation.espressif.com/esp32-s3-pico-1_datasheet_en.pdf")

# bq25120A SLUSD08A, YFP (DSBGA-25)
BQ25120A = box("BQ25120A", [(
    [P("A2", "IN", "w"), P("A3", "PMID", "x"), P("B3", "PMID", "x"), None,
     P("B1", "BAT", "x"), P("B2", "BAT", "x"), P("C3", "TS", "i"), None,
     P("C1", "ISET", "x"), P("C2", "ILIM", "x"), P("D1", "IPRETERM", "x"), None,
     P("E2", "CD", "i"), P("E3", "LSCTRL", "i"), P("E1", "~{MR}", "i"), None,
     P("A1", "GND", "w"), P("D5", "GND", "w"), P("A5", "PGND", "w")],
    [P("A4", "SW", "x"), P("B5", "SYS", "x"), None,
     P("B4", "VINLS", "x"), P("C4", "VINLS", "x"), P("C5", "LS/LDO", "x"), None,
     P("E4", "SDA"), P("E5", "SCL", "i"), None,
     P("D2", "~{INT}", "c"), P("D4", "~{PG}", "c"), P("D3", "~{RESET}", "c")])],
    value="BQ25120AYFPR", footprint="watch1:TI_DSBGA-25_2.5x2.5mm_Layout5x5_P0.5mm",
    datasheet="https://www.ti.com/lit/ds/symlink/bq25120a.pdf")

# TPS63900 SLVSET3D, DSK (WSON-10)
TPS63900 = box("TPS63900", [(
    [P(10, "VIN", "w"), P(1, "EN", "i"), P(2, "SEL", "i"), None,
     P(3, "CFG1", "x"), P(4, "CFG2", "x"), P(5, "CFG3", "x"), None, P(8, "GND", "w"),
     P(11, "EP", "w")],
    [P(9, "LX1", "x"), P(7, "LX2", "x"), None, P(6, "VOUT", "x")])],
    value="TPS63900DSKR", footprint="Package_SON:WSON-10-1EP_2.5x2.5mm_P0.5mm_EP1.2x2mm",
    datasheet="https://www.ti.com/lit/ds/symlink/tps63900.pdf")


def tps6284x(value):
    # SLVSEC6D, DLC (SON-8): TPS62840 sets 1.8-3.3 V, TPS62841 0.8-1.55 V
    return box("TPS6284xDLC", [(
        [P(2, "VIN", "w"), P(4, "EN", "i"), P(3, "MODE", "i"), P(6, "STOP", "i"), None,
         P(1, "GND", "w")],
        [P(7, "SW", "x"), P(8, "VOS", "x"), None, P(5, "VSET", "x")])],
        value=value, footprint="Package_SON:VSON-8_1.5x2mm_P0.5mm",
        datasheet="https://www.ti.com/lit/ds/symlink/tps62840.pdf")


TPS6284 = tps6284x("TPS6284x")

# TPS22916 SLVSDO5F, YFP (WCSP-4)
TPS22916 = box("TPS22916", [(
    [P("A2", "VIN", "w"), P("B2", "ON", "i"), P("B1", "GND", "w")],
    [P("A1", "VOUT", "x")])],
    value="TPS22916CYFPR", footprint="watch1:TI_DSBGA-4_0.78x0.78mm_Layout2x2_P0.4mm",
    datasheet="https://www.ti.com/lit/ds/symlink/tps22916.pdf")

# TLV741P SBVS309A, DQN (X2SON-4) + thermal pad (5)
TLV741P = box("TLV741P_DQN", [(
    [P(4, "IN", "w"), P(3, "EN", "i"), P(2, "GND", "w"), P(5, "PAD", "w")],
    [P(1, "OUT", "x")])],
    value="TLV741P", footprint="Package_SON:Texas_X2SON-4_1x1mm_P0.65mm",
    datasheet="https://www.ti.com/lit/ds/symlink/tlv741p.pdf")

# TCA6416A SCPS194F, RTW (WQFN-24)
TCA6416A = box("TCA6416A_RTW", [(
    [P(21, "VCCP", "w"), P(23, "VCCI", "w"), P(9, "GND", "w"), None,
     P(20, "SDA"), P(19, "SCL", "i"), P(22, "~{INT}", "c"), P(24, "~{RESET}", "i"),
     P(18, "ADDR", "i"), P(25, "PAD", "w")],
    [P(i + 1, f"P0{i}") for i in range(8)] + [P(10 + i, f"P1{i}") for i in range(8)])],
    value="TCA6416ARTWR", footprint="Package_DFN_QFN:Texas_RTW_WQFN-24-1EP_4x4mm_P0.5mm_EP2.7x2.7mm",
    datasheet="https://www.ti.com/lit/ds/symlink/tca6416a.pdf")

# SN74CBTLV3245A SCDS034N, RGY (VQFN-20) + thermal pad (21)
CBTLV3245 = box("SN74CBTLV3245A", [(
    [P(i + 1, f"A{i}", "x") for i in range(1, 9)] + [None, P(19, "~{OE}", "i"),
                                                    P(20, "VCC", "w"), P(10, "GND", "w"),
                                                    P(1, "NC", "n"), P(21, "PAD", "w")],
    [P(19 - i, f"B{i}", "x") for i in range(1, 9)])],
    value="SN74CBTLV3245ARGYR", footprint="Package_DFN_QFN:Texas_RGY_R-PVQFN-N20_EP2.05x3.05mm",
    datasheet="https://www.ti.com/lit/ds/symlink/sn74cbtlv3245a.pdf")

# LSM6DSO DS12140 rev 3, LGA-14
LSM6DSO = box("LSM6DSO", [(
    [P(8, "VDD", "w"), P(5, "VDDIO", "w"), P(6, "GND", "w"), P(7, "GND", "w"), None,
     P(14, "SDA"), P(13, "SCL", "i"), P(1, "SDO/SA0", "i"), P(12, "CS", "i")],
    [P(4, "INT1", "o"), P(9, "INT2", "o"), None, P(2, "SDx", "x"), P(3, "SCx", "x"),
     P(10, "OCS_Aux", "x"), P(11, "SDO_Aux", "x")])],
    value="LSM6DSV16XTR", footprint="Package_LGA:LGA-14_3x2.5mm_P0.5mm_LayoutBorder3x4y",
    datasheet="https://www.st.com/resource/en/datasheet/lsm6dsv16x.pdf",
    notes="LSM6DSV16X (2026-12-05 parts pass, was LSM6DSO): same LGA-14L and the same pins used here; "
          "on-chip sensor fusion (SFLP) and a finer machine-learning core, about 1 euro more")

# TMAG5273 SLYS045C, SOT-23-6 (A1: address 35h)
TMAG5273 = box("TMAG5273", [(
    [P(4, "VCC", "w"), P(2, "GND", "w"), P(3, "TEST", "w")],
    [P(6, "SDA"), P(1, "SCL", "i"), P(5, "INT", "c")])],
    value="TMAG5273A1QDBVR", footprint="Package_TO_SOT_SMD:SOT-23-6",
    datasheet="https://www.ti.com/lit/ds/symlink/tmag5273.pdf")

# no datasheet read: placeholders (UNVERIFIED in each Description)
MAX17048 = box("MAX17048", [(
    [P(3, "VDD", "w"), P(2, "CELL", "x"), P(4, "GND", "w"), P(9, "EP", "w")],
    [P(8, "SDA"), P(7, "SCL", "i"), P(5, "~{ALRT}", "c"), P(1, "CTG", "x"), P(6, "QSTRT", "i")])],
    value="MAX17048G+T10", footprint="Package_DFN_QFN:TDFN-8-1EP_2x2mm_P0.5mm_EP0.8x1.2mm",
    datasheet="MAX17048/MAX17049 rev 7, pin/bump descriptions")
# MAXM86161A (Analog Devices, rev 1 4/23): single VLED supply, internal LDO
MAXM86161 = box("MAXM86161A", [(
    [P(5, "VLED", "w"), P(3, "LDO_EN", "i"), P(4, "VLDO", "x"), P(12, "VREF", "x"), None,
     P(9, "PGND", "w"), P(10, "GND_DIG", "w"), P(11, "GND_ANA", "w")],
    [P(1, "SDA"), P(2, "SCL", "i"), P(14, "INTB", "c"), P(13, "GPIO", "b"), None,
     P(6, "N.C. (LED3)", "n"), P(7, "N.C. (LED2)", "n"), P(8, "N.C. (LED1)", "n")])],
    value="MAXM86161AEFD+", footprint="watch1:Maxim_OLGA-14_2.9x4.3mm_F142A4")
# MAX30208 (Maxim 19-100318), 2 x 2 mm thin LGA-10
MAX30208 = box("MAX30208", [(
    [P(1, "VDD", "w"), P(2, "VDD", "w"), P(3, "VDD", "w"), P(4, "GND", "w"), P(5, "GND", "w"),
     P(6, "GND", "w")],
    [P(8, "SDA"), P(9, "SCL", "i"), P(10, "GPIO0/INTB", "c"), P(7, "GPIO1", "b")])],
    value="MAX30208CLB+", footprint="watch1:Maxim_LGA-10_2x2mm_L1022")
# APS512XXN-OBR-BG: ball map from the maker's CAD model (part_info v1.1,
# 2026-03-11): 24 balls, A1 empty, DNU balls left open
APS512 = box("APS512XXN-OBR-BG", [(
    [P("D1", "VDD", "w"), P("E4", "VDD", "w"), P("C1", "VSS", "w"), P("E5", "VSS", "w"), None,
     P("B2", "CLK", "i"), P("A3", "~{CE}", "i"), P("C3", "DQS/DM"), None]
    + [P(b, "DNU", "n") for b in ("A2", "A4", "A5", "B1", "B3", "B4", "B5", "C2", "C5")],
    [P(b, f"DQ{i}") for i, b in enumerate(("D3", "D2", "C4", "D4", "D5", "E3", "E2", "E1"))])],
    value="APS512XXN-OBR-BG", footprint="watch1:APMemory_BGA-24_6x8mm_Layout5x5_P1.0mm")
XT26G08D = box("XT26G08D", [(
    [P(8, "VCC", "w"), P(4, "GND", "w"), P(9, "EP", "x"), None, P(6, "SCLK", "i"),
     P(1, "~{CS}", "i")],
    [P(5, "SI/SIO0"), P(2, "SO/SIO1"), P(3, "~{WP}/SIO2"), P(7, "SIO3")])],
    value="XT26G08DWSIGA", footprint="Package_SON:WSON-8-1EP_8x6mm_P1.27mm_EP3.4x4.3mm",
    datasheet="XT26G08D rev 1.1 (2024-09-26), pin description")

# Tailor Pixels TOH143XRT-01CG2, module interface table (31 pins)
_DISP = [(1, "GND"), (2, "TP_INT"), (3, "TP_RST"), (4, "TP_SDA"), (5, "TP_SCL"), (6, "TP_3.3V"),
         (7, "GND"), (8, "IOVCC"), (9, "VCI"), (10, "VBAT"), (11, "VCI_EN"), (12, "GND"),
         (13, "MTP_PWR"), (14, "RESET"), (15, "CSX"), (16, "SDI (D0)"), (17, "DCX (D1)"),
         (18, "SCL"), (19, "D(1) (D3)"), (20, "D(0) (D2)"), (21, "TE"), (22, "GND"), (23, "D1P"),
         (24, "D1N"), (25, "GND"), (26, "CLKP"), (27, "CLKN"), (28, "GND"), (29, "D0P"),
         (30, "D0N"), (31, "GND")]
DISPLAY_FPC = box("TOH143XRT_FPC", [([P(n, nm, "x") for n, nm in _DISP], [])],
                  ref="J", value="OK-F302-31115", footprint="watch1:OCN_OK-F302-31115_1x31_P0.30mm",
                  notes="OCN 0.3 mm FPC connector, 1.0 mm high, front flip: the part the TOH143XRT drawing names for its tail")


def pads(n, name, ref="J"):
    return box(name, [([P(i + 1, f"{i + 1}", "x") for i in range(n)], [])], ref=ref, value=name,
               footprint="watch1:Pads_2_P2.0mm_1.2x1.6mm")


PADS2 = pads(2, "PADS_2")

# the back flex (heart rate, skin temperature) and the main board's socket
_FLEX = [P(1, "GND", "x"), P(2, "3V3", "x"), P(3, "SDA", "x"), P(4, "SCL", "x"),
         P(5, "PPG_INT_N", "x"), P(6, "TEMP_INT_N", "x"), P(7, "PPG_LDO_EN", "x"), P(8, "GND", "x"),
         P(9, "I2S_BCLK", "x"), P(10, "I2S_WS", "x"), P(11, "I2S_DIN", "x"), P(12, "GND", "x")]
FLEX_SOCKET = box("BACKFLEX_SOCKET", [(_FLEX, [])], ref="J", value="F32Q-1A7H1-11012",
                  footprint="Connector_FFC-FPC:Amphenol_F32Q-1A7x1-11012_1x12-1MP_P0.5mm_Horizontal",
                  notes="Amphenol F32Q, 12 contacts, 0.5 mm, about 1 mm high: the back flex's tail plugs in here")
FLEX_TAIL = box("BACKFLEX_TAIL", [(_FLEX, [])], ref="J", value="FPC tail 12 x 0.5 mm",
                footprint="watch1:FPC_Tail_1x12_P0.5mm",
                notes="the flex's own contacts, stiffened to the thickness the F32Q takes")

# ICS-43434 with KiCad's pin numbers, SD as tri-state: two microphones share
# I2S_DIN, each driving only its own slot (contract §7.5)
ICS43434 = box("ICS-43434", [(
    [P(5, "VDD", "w"), P(3, "GND", "w"), P(2, "LR", "i")],
    [P(1, "WS", "i"), P(4, "SCK", "i"), P(6, "SD", "t")])],
    value="ICS-43434", footprint="Sensor_Audio:InvenSense_ICS-43434-6_3.5x2.65mm")


# GW5A-LV25MG121: UG985 1.9.5E "Pin List MG121N", saved as gw5a25_mg121n.csv
def _fpga():
    rows = list(csv.reader(open(os.path.join(HERE, "gw5a25_mg121n.csv"))))
    keep = ("SSPI_CS_N", "SSPI_CLK", "SSPI_WPN", "SI", "SO", "TDI", "TDO", "TMS", "TCK", "DONE",
            "READY", "RECONFIGN", "CLKHOLD_N", "MCS_N", "CCLK", "MOSI", "MISO", "D01", "D02")

    def short(name):
        out = []
        for part in name.split("="):
            toks = part.replace("[5]", "").split("/")
            out += [toks[0]] + [t for t in toks[1:] if t in keep or t.startswith("GCLK")]
        return "/".join(dict.fromkeys(out))

    balls = {}
    for ball, name, bank in rows[1:]:
        balls[ball] = (short(name), bank)
    groups = [("0", "1"), ("2", "3"), ("4", "5", "10"), ("6", "7"), ("N/A",), ("MIPI",)]
    units = []
    for g in groups:
        ps = sorted([(b, n, k) for b, (n, k) in balls.items() if k in g],
                    key=lambda t: (t[2], t[1]))
        if g == ("N/A",):
            pw = [x for x in ps if not x[1].startswith(("VSS", "NC"))]
            gnd = [x for x in ps if x[1].startswith(("VSS", "NC"))]
            units.append(([P(b, n, "w") for b, n, _ in pw],
                          [P(b, n, "n" if n == "NC" else "w") for b, n, _ in gnd]))
            continue
        t = "n" if g == ("MIPI",) else "b"
        half = (len(ps) + 1) // 2
        units.append(([P(b, f"{n} [{k}]" if t == "b" else n, t) for b, n, k in ps[:half]],
                      [P(b, f"{n} [{k}]" if t == "b" else n, t) for b, n, k in ps[half:]]))
    return box("GW5A-LV25MG121", units, value="GW5A-LV25MG121NC1/I0",
               footprint="watch1:Gowin_MBGA-121_6x6mm_Layout11x11_P0.5mm",
               datasheet="UG985 1.9.5E (GW5A-25 pinout), UG704 (configuration)")


FPGA = _fpga()
FPGA_UNITS = {"bank0_1": 1, "bank2_3": 2, "config": 3, "bank6_7": 4, "power": 5, "mipi": 6}
