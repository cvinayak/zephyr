# SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
# SPDX-License-Identifier: Apache-2.0
"""Generate hdt_overview.pptx: LE HDT PHY support in the Zephyr BT Controller."""

import os
import sys

from pptx import Presentation
from pptx.dml.color import RGBColor
from pptx.enum.dml import MSO_LINE_DASH_STYLE
from pptx.enum.shapes import MSO_CONNECTOR, MSO_SHAPE
from pptx.enum.text import MSO_ANCHOR, PP_ALIGN
from pptx.oxml.ns import qn
from pptx.util import Inches, Pt

NAVY = RGBColor(0x1F, 0x3A, 0x5F)
BLUE = RGBColor(0x2E, 0x6D, 0xA4)
LBLUE = RGBColor(0xDC, 0xE8, 0xF4)
GREEN = RGBColor(0xD9, 0xEE, 0xD9)
ORANGE = RGBColor(0xFB, 0xE3, 0xC8)
GREY = RGBColor(0xEE, 0xEE, 0xEE)
DGREY = RGBColor(0x55, 0x55, 0x55)
RED = RGBColor(0xC0, 0x30, 0x30)
BLACK = RGBColor(0, 0, 0)
WHITE = RGBColor(0xFF, 0xFF, 0xFF)
FONT = "Calibri"


def text(slide, x, y, w, h, lines, size=14, bold=False, color=BLACK,
         align=PP_ALIGN.LEFT, anchor=MSO_ANCHOR.TOP):
    """Add a text box; lines is a str or list of str / (str, dict) tuples."""
    tb = slide.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf = tb.text_frame
    tf.word_wrap = True
    tf.vertical_anchor = anchor
    for m in ("margin_left", "margin_right", "margin_top", "margin_bottom"):
        setattr(tf, m, Inches(0.03))
    if isinstance(lines, str):
        lines = [lines]
    for i, item in enumerate(lines):
        s, opt = (item, {}) if isinstance(item, str) else item
        p = tf.paragraphs[0] if i == 0 else tf.add_paragraph()
        p.alignment = opt.get("align", align)
        r = p.add_run()
        r.text = s
        r.font.name = FONT
        r.font.size = Pt(opt.get("size", size))
        r.font.bold = opt.get("bold", bold)
        r.font.color.rgb = opt.get("color", color)
        if "space" in opt:
            p.space_before = Pt(opt["space"])
    return tb


def box(slide, x, y, w, h, label="", fill=LBLUE, size=12, bold=False,
        line=NAVY, color=BLACK, shape=MSO_SHAPE.RECTANGLE, dash=False):
    shp = slide.shapes.add_shape(shape, Inches(x), Inches(y), Inches(w), Inches(h))
    shp.shadow.inherit = False
    if fill is None:
        shp.fill.background()
    else:
        shp.fill.solid()
        shp.fill.fore_color.rgb = fill
    shp.line.color.rgb = line
    shp.line.width = Pt(1)
    if dash:
        shp.line.dash_style = MSO_LINE_DASH_STYLE.DASH
    tf = shp.text_frame
    tf.word_wrap = True
    for m in ("margin_left", "margin_right", "margin_top", "margin_bottom"):
        setattr(tf, m, Inches(0.02))
    tf.vertical_anchor = MSO_ANCHOR.MIDDLE
    for i, s in enumerate(label.split("\n") if label else []):
        p = tf.paragraphs[0] if i == 0 else tf.add_paragraph()
        p.alignment = PP_ALIGN.CENTER
        r = p.add_run()
        r.text = s
        r.font.name = FONT
        r.font.size = Pt(size)
        r.font.bold = bold
        r.font.color.rgb = color
    return shp


def line(slide, x1, y1, x2, y2, color=NAVY, width=1.25, head=False, tail=True,
         dash=None):
    c = slide.shapes.add_connector(MSO_CONNECTOR.STRAIGHT, Inches(x1), Inches(y1),
                                   Inches(x2), Inches(y2))
    c.line.color.rgb = color
    c.line.width = Pt(width)
    if dash is not None:
        c.line.dash_style = dash
    ln = c.line._get_or_add_ln()
    if head:
        ln.append(ln.makeelement(qn("a:headEnd"), {"type": "triangle"}))
    if tail:
        ln.append(ln.makeelement(qn("a:tailEnd"), {"type": "triangle"}))
    return c


def table(slide, x, y, w, rows, col_w, size=12, row_h=0.36, hl_last=False):
    shp = slide.shapes.add_table(len(rows), len(rows[0]), Inches(x), Inches(y),
                                 Inches(w), Inches(row_h * len(rows)))
    tbl = shp.table
    for i, cw in enumerate(col_w):
        tbl.columns[i].width = Inches(cw)
    for r, row in enumerate(rows):
        tbl.rows[r].height = Inches(row_h)
        for c, val in enumerate(row):
            cell = tbl.cell(r, c)
            cell.margin_top = cell.margin_bottom = Inches(0.02)
            cell.vertical_anchor = MSO_ANCHOR.MIDDLE
            cell.fill.solid()
            if r == 0:
                cell.fill.fore_color.rgb = NAVY
            elif hl_last and r == len(rows) - 1:
                cell.fill.fore_color.rgb = ORANGE
            else:
                cell.fill.fore_color.rgb = LBLUE if r % 2 else WHITE
            tf = cell.text_frame
            tf.paragraphs[0].text = ""
            run = tf.paragraphs[0].add_run()
            run.text = val
            run.font.name = FONT
            run.font.size = Pt(size)
            run.font.bold = r == 0 or (hl_last and r == len(rows) - 1)
            run.font.color.rgb = WHITE if r == 0 else BLACK
            tf.paragraphs[0].alignment = PP_ALIGN.LEFT if c == 0 else PP_ALIGN.CENTER
    return shp


def new_slide(prs, title):
    s = prs.slides.add_slide(prs.slide_layouts[6])
    bar = s.shapes.add_shape(MSO_SHAPE.RECTANGLE, 0, 0, prs.slide_width, Inches(0.85))
    bar.fill.solid()
    bar.fill.fore_color.rgb = NAVY
    bar.line.fill.background()
    bar.shadow.inherit = False
    text(s, 0.4, 0.1, 12.5, 0.65, title, size=26, bold=True, color=WHITE,
         anchor=MSO_ANCHOR.MIDDLE)
    return s


def slide_title(prs):
    s = prs.slides.add_slide(prs.slide_layouts[6])
    bg = s.shapes.add_shape(MSO_SHAPE.RECTANGLE, 0, Inches(2.2), prs.slide_width,
                            Inches(1.9))
    bg.fill.solid()
    bg.fill.fore_color.rgb = NAVY
    bg.line.fill.background()
    bg.shadow.inherit = False
    text(s, 0.6, 2.35, 12.1, 1.6,
         "LE HDT PHY in the Zephyr Controller\n(emulated on nRF LE 2M)",
         size=36, bold=True, color=WHITE, anchor=MSO_ANCHOR.MIDDLE)
    text(s, 0.6, 4.5, 12.1, 2.2, [
        ("Bluetooth LE High Data Throughput (Core v7.0), branch github_hdt", {"size": 20}),
        ("Scope: ACL and CIS on HDT, short format and packet format 0, HDT2..HDT7.5, "
         "ACL and CIS packet format 1 with payload windows 2..4, no encryption",
         {"size": 18, "color": DGREY, "space": 10}),
        ("BIG Broadcaster and Synchronized Receiver on HDT2 / HDT4 (PF0), packet "
         "coding in the radio HAL. Next: Link Quality Feedback, encryption",
         {"size": 18, "color": DGREY, "space": 4}),
    ])


def slide_msc(prs):
    s = new_slide(prs, "PHY Update to LE HDT: message sequence")
    lanes = {"CH": 0.95, "CC": 4.3, "AIR": 6.67, "PC": 9.05, "PH": 12.4}
    names = {"CH": "Central Host", "CC": "Central Controller", "AIR": "(air)",
             "PC": "Peripheral Controller", "PH": "Peripheral Host"}
    top, bottom = 1.0, 6.6
    for k, x in lanes.items():
        if k == "AIR":
            text(s, x - 0.6, top, 1.2, 0.35, names[k], size=12, color=DGREY,
                 align=PP_ALIGN.CENTER)
            line(s, x, top + 0.4, x, bottom, color=RGBColor(0xAA, 0xAA, 0xAA),
                 width=0.75, tail=False, dash=MSO_LINE_DASH_STYLE.DASH)
            continue
        box(s, x - 0.85, top, 1.7, 0.4, names[k], fill=LBLUE, size=12, bold=True)
        line(s, x, top + 0.4, x, bottom, color=DGREY, width=1, tail=False)

    y = [1.55]

    def arrow(a, b, label, both=False, dy=0.42, lines_=1):
        x1, x2 = lanes[a], lanes[b]
        lh = 0.24 * lines_
        text(s, min(x1, x2) + 0.05, y[0], abs(x2 - x1) - 0.1, lh, label, size=12,
             align=PP_ALIGN.CENTER)
        line(s, x1, y[0] + lh + 0.02, x2, y[0] + lh + 0.02, head=both)

    def step(dy):
        y[0] += dy

    def note(a, b, label, fill=GREY, h=0.32):
        x1, x2 = lanes[a], lanes[b]
        box(s, x1 - 0.1, y[0], x2 - x1 + 0.2, h, label, fill=fill, size=12,
            line=DGREY)

    arrow("CH", "CC", "HCI_LE_Set_Default_PHY")
    step(0.38)
    note("CC", "PC", "Connection established, ACL on LE 1M / 2M")
    step(0.36)
    arrow("CH", "CC", "HCI_LE_Set_PHY (TX/RX_PHYs bit 4 = HDT)")
    step(0.36)
    arrow("CC", "CH", "HCI_Command_Status")
    step(0.34)
    arrow("CC", "PC", "LL_PHY_REQ (TX_PHYS = RX_PHYS: bit 4 HDT)")
    step(0.36)
    arrow("PC", "CC", "LL_PHY_RSP (bit 4 HDT)")
    step(0.36)
    arrow("CC", "PC", "LL_PHY_UPDATE_IND [v2]: PHY_C_TO_P = PHY_P_TO_C = HDT\n"
          "Instant, Refresh = 0, MIC_Length\n"
          "Address = 40-bit HPA (generated by Central)", lines_=3)
    step(0.92)
    note("CC", "PC", "At Instant: both switch to HDT, Access Address = HPA[31:0]",
         fill=GREEN)
    step(0.38)
    arrow("CC", "CH", "HCI_LE_PHY_Update_Complete (0x05)")
    arrow("PC", "PH", "HCI_LE_PHY_Update_Complete (0x05)")
    step(0.4)
    arrow("CH", "CC", "HCI ACL Data")
    arrow("CC", "PC", "LL HDT PF0 data PDUs", both=True)
    arrow("PC", "PH", "HCI ACL Data")
    step(0.38)
    arrow("CC", "CH", "HCI_Number_Of_Completed_Packets")
    step(0.4)
    note("CH", "PH", "Return: HCI_LE_Set_PHY (2M) -> LL_PHY_REQ / RSP / UPDATE_IND -> "
         "HCI_LE_PHY_Update_Complete (0x02)", fill=ORANGE)

    text(s, 0.4, 6.7, 12.5, 0.75, [
        ("Host API: BT_GAP_LE_PHY_HDT. HDT is refused when the link is encrypted "
         "(Encryption Key Schedule not supported yet).", {"size": 12, "color": DGREY}),
        ("Before LL_PHY_REQ, HCI_LE_Set_PHY queues Feature Page 1, LL_HDT_CONFIG_REQ / RSP "
         "(0x42 / 0x43) and LL_LENGTH_REQ [v2] when not done yet.",
         {"size": 12, "color": DGREY}),
    ])


def slide_cis_msc(prs):
    s = new_slide(prs, "CIS establishment on LE HDT: message sequence")
    lanes = {"CH": 0.95, "CC": 4.3, "AIR": 6.67, "PC": 9.05, "PH": 12.4}
    names = {"CH": "Central Host", "CC": "Central Controller", "AIR": "(air)",
             "PC": "Peripheral Controller", "PH": "Peripheral Host"}
    top, bottom = 1.0, 6.6
    for k, x in lanes.items():
        if k == "AIR":
            text(s, x - 0.6, top, 1.2, 0.35, names[k], size=12, color=DGREY,
                 align=PP_ALIGN.CENTER)
            line(s, x, top + 0.4, x, bottom, color=RGBColor(0xAA, 0xAA, 0xAA),
                 width=0.75, tail=False, dash=MSO_LINE_DASH_STYLE.DASH)
            continue
        box(s, x - 0.85, top, 1.7, 0.4, names[k], fill=LBLUE, size=12, bold=True)
        line(s, x, top + 0.4, x, bottom, color=DGREY, width=1, tail=False)

    y = [1.55]

    def arrow(a, b, label, both=False, lines_=1):
        x1, x2 = lanes[a], lanes[b]
        lh = 0.24 * lines_
        text(s, min(x1, x2) + 0.05, y[0], abs(x2 - x1) - 0.1, lh, label, size=12,
             align=PP_ALIGN.CENTER)
        line(s, x1, y[0] + lh + 0.02, x2, y[0] + lh + 0.02, head=both)

    def step(dy):
        y[0] += dy

    def note(a, b, label, fill=GREY, h=0.32):
        x1, x2 = lanes[a], lanes[b]
        box(s, x1 - 0.1, y[0], x2 - x1 + 0.2, h, label, fill=fill, size=12,
            line=DGREY)

    note("CC", "PC", "ACL connected (any PHY); CIS reuses the ACL CRCInit")
    step(0.38)
    arrow("CH", "CC", "HCI_LE_Set_CIG_Parameters\n(C_To_P / P_To_C PHY bit 4 HDT)",
          lines_=2)
    step(0.56)
    arrow("CH", "CC", "HCI_LE_Create_CIS")
    box(s, lanes["CC"] + 0.15, y[0] + 0.02, 1.9, 0.3, "Generate unique HPA",
        fill=GREEN, size=11, line=DGREY)
    step(0.4)
    arrow("CC", "PC", "LL_CIS_REQ [v2]: PHYs HDT, Rates, Config_ID 0,\n"
          "Payload Windows 1..4, MIC_Length 0, SE_Length", lines_=2)
    step(0.58)
    arrow("PC", "PH", "HCI_LE_CIS_Request")
    step(0.32)
    arrow("PH", "PC", "HCI_LE_Accept_CIS_Request")
    step(0.32)
    arrow("PC", "CC", "LL_CIS_RSP")
    step(0.34)
    arrow("CC", "PC", "LL_CIS_IND [v2]: AA = HPA[31:0], PCA-H = HPA[39:32]")
    step(0.36)
    note("CC", "PC", "At CIS anchor: HDT short format, PF0 or PF1 packets",
         fill=GREEN)
    step(0.38)
    arrow("CC", "CH", "HCI_LE_CIS_Established (PHY 0x05)")
    arrow("PC", "PH", "HCI_LE_CIS_Established (PHY 0x05)")
    step(0.38)
    arrow("CC", "PC", "ISO data, HDT PF0 / PF1 (CIE in Initial Portion MD bit)", both=True)

    text(s, 0.4, 6.7, 12.5, 0.75, [
        ("Peripheral rejects: asymmetric HDT / GFSK, short [v2] PDU, rates not allowed "
         "or none with BN > 0, window too large, MIC, Max_PDU > 242.", {"size": 12, "color": DGREY}),
        ("Host: BT_GAP_LE_PHY_HDT in ISO QoS, mapped to HCI CIG PHY bit 4. "
         "bsim: cis.hdt (1 Central, 2 Peripherals), cis.hdt_pf1, cis.hdt_pf1_mixed_sdu.",
         {"size": 12, "color": DGREY}),
    ])


def slide_formats(prs):
    s = new_slide(prs, "HDT packet formats: implementation coverage")
    table(s, 0.4, 1.1, 12.5, [
        ["Packet format / feature (Core v7.0, Vol 6 Part B 2.7)", "ACL", "CIS", "BIG",
         "Notes"],
        ["Short format (RI = 0): Control Header only, MD / CIE", "Yes", "Yes", "-",
         "ack-only; CIS Null PDU"],
        ["PF0 (PFI = 0), one PDU, Initial Portion, CRC-32", "Yes", "Yes", "Yes",
         "BIS: CSSN / CSTF, no Rx Portion"],
        ["PF0 Extended Header (XHP): length, Link Quality, Stop, NPI", "Yes", "Yes", "No",
         "Tx: Stop (ACL), NPI; LQ not sent"],
        ["PF0 Rx Portion (RxPP)", "Rx", "Rx", "-", "parsed; not sent, acks by NESN"],
        ["PF1 (PFI = 1): blocks, Tx / Rx Portions, PHY INT", "Yes", "Yes", "-",
         "bit 82; Tx one block per payload, no Rx Portion"],
        ["Payload window 2..4 (HDT Config exchange)", "Yes", "Yes", "-",
         "Rx window <= Rx buffers"],
        ["Rates HDT2..HDT7.5 (RI = 1..5)", "Yes", "Yes", "HDT2, 4",
         "HDT3+ on Nordic 4M (nRF54L)"],
        ["MIC 64 / 128-bit, Encryption Key Schedule", "No", "No", "No", "refused on HDT"],
        ["HDT test packets", "-", "-", "-", "not started"],
    ], [5.9, 0.8, 0.8, 1.0, 4.0], size=13, row_h=0.42)
    text(s, 0.4, 5.55, 12.5, 1.8, [
        ("Implemented: short format, PF0 with Extended Header (Tx: Stop, NPI) and Rx "
         "Portion parsing, HDT2 to HDT7.5, ACL and CIS PF1, BIS PF0.",
         {"bold": True, "color": NAVY}),
        ("Received packets that violate the format (PF1 beyond the payload window, "
         "invalid Rx / Tx Portion, unknown feature) terminate the link with 0x49.", {"space": 6}),
        ("Emulation limit: 8-bit nRF LENGTH caps the payload at 242 octets per packet.",
         {"space": 4, "color": DGREY}),
    ], size=14)


def slide_phys(prs):
    s = new_slide(prs, "PHYs in the Controller and the radio mode used on air")
    table(s, 0.4, 1.05, 12.5, [
        ["PHY (Controller)", "Kconfig", "nRF radio mode on air", "SoCs",
         "Interop"],
        ["LE 1M", "always", "Ble_1Mbit (GFSK)", "all nRF", "Bluetooth"],
        ["LE 2M", "BT_CTLR_PHY_2M", "Ble_2Mbit (GFSK)", "nRF52, 53, 54L",
         "Bluetooth"],
        ["LE Coded S2 / S8", "BT_CTLR_PHY_CODED", "Ble_LR125/500Kbit", "nRF52811/20/33/40, 53, 54L",
         "Bluetooth"],
        ["Nordic 4M (proprietary)", "BT_CTLR_PHY_4M", "Nrf_4Mbit_0BT6 (GFSK)", "nRF54L",
         "Nordic only"],
        ["BIG on LE 2M, unencrypted", "PHY_4M, no PHY_HDT", "Nrf_4Mbit_0BT6 (GFSK)",
         "nRF54L", "Nordic only"],
        ["LE HDT, HDT2 (emulated)", "BT_CTLR_PHY_HDT", "Ble_2Mbit + HDT framing",
         "2M capable nRF", "this emulation"],
        ["LE HDT, HDT3..HDT7.5 (emulated)", "+ BT_CTLR_PHY_4M", "Nrf_4Mbit_0BT6 + HDT framing",
         "nRF54L", "this emulation"],
    ], [3.0, 2.3, 3.2, 2.5, 1.5], size=11, row_h=0.32)
    text(s, 0.4, 4.0, 6.1, 3.4, [
        ("HDT2 and HDT4 on Nordic 2M / 4M: yes, emulated",
         {"bold": True, "color": NAVY}),
        ("HDT2 is sent with the LE 2M radio mode, HDT3 and faster (HDT4) with the "
         "Nordic 4M mode when BT_CTLR_PHY_4M is enabled (nRF54L); without it the "
         "Controller offers HDT2 only. Framing, HPA access address, HEC-C, CRC-32, "
         "packet formats, windows and air time follow Core v7.0.", {"space": 4}),
        ("Interoperable with compliant LE HDT radios: no", {"bold": True, "color": RED,
                                                            "space": 10}),
        ("The LE HDT PHY (Vol 6 Part A 7) uses coherent pi/4 QPSK (HDT2, HDT3), 8PSK "
         "(HDT4) and 16QAM (HDT6, HDT7.5), convolutional coding with puncturing, "
         "training sequences and a 2 Mb/s rate 1/2 Control Header. nRF52/53/54L radios "
         "are GFSK only, so the waveform differs; peers interoperate only with the "
         "same emulation (nRF boards, bsim).", {"space": 4, "size": 13}),
    ], size=14)
    box(s, 6.75, 4.0, 6.15, 0.45, "Plan to interoperate", fill=ORANGE, size=15,
        bold=True)
    text(s, 6.85, 4.5, 6.0, 2.9, [
        "1. Requires a radio with an LE HDT modem (PSK / QAM, FEC, training "
        "sequences); not possible on current nRF GFSK radios in software.",
        ("2. Done: packet build, HEC-C, HEC-P, CRC-32, and radio mode and air time "
         "from RI are behind the radio HAL (hal/radio_hdt.h, radio_hdt.c), so a "
         "modem does them in hardware.", {"space": 4}),
        ("3. Until then, mark the emulation as non compliant: separate Kconfig and "
         "keep feature bits 77..85 off towards unknown peers (vendor check) so "
         "compliant peers never select HDT with it.", {"space": 4}),
        ("4. Validate with an HDT capable tester (RF PHY and LL conformance) once "
         "silicon is available.", {"space": 4}),
    ], size=13)


def slide_packet(prs):
    s = new_slide(prs, "HDT packet format as emulated on nRF LE 2M / 4M")
    text(s, 0.4, 1.0, 12.5, 0.4, "On-air nRF 2M / 4M packet, PF0 (octets, not to scale)",
         size=16, bold=True, color=NAVY)
    fields = [("Preamble\n2", 0.95, GREY), ("AA\n4", 1.15, GREY), ("S0\n1", 0.6, GREY),
              ("LEN\n1", 0.7, GREY), ("Control Header\n8", 2.1, LBLUE),
              ("Initial Portion\n1", 1.5, GREEN), ("Payload\n0..242", 2.2, WHITE),
              ("CRC-32\n4", 1.0, GREEN), ("nRF CRC-24\n3", 1.3, GREY)]
    x, y, h = 0.4, 1.45, 0.75
    pos = {}
    for label, w, fill in fields:
        box(s, x, y, w, h, label, fill=fill, size=13)
        pos[label.split("\n")[0]] = (x, w)
        x += w
    text(s, pos["AA"][0], y + h, pos["AA"][1], 0.3, "= HPA[31:0]", size=12,
         color=DGREY, align=PP_ALIGN.CENTER)
    text(s, pos["S0"][0], y + h, pos["S0"][1], 0.3, "= 0", size=12,
         color=DGREY, align=PP_ALIGN.CENTER)

    # Control Header expansion (bits)
    ch_x, ch_w = pos["Control Header"]
    text(s, 0.4, 2.65, 6, 0.35, "Control Header: 57 bits + 7 pad bits = 8 octets",
         size=14, bold=True, color=NAVY)
    bits = [("HPA-A\n16", 1.6), ("NESN\n3", 0.75), ("PFI\n1", 0.6), ("RI\n3", 0.6),
            ("RFU\n1", 0.6), ("PDU Ctrl\n9", 1.0), ("HEC-C\n24", 1.75), ("pad\n7", 0.7)]
    bx, by = 0.4, 3.05
    for label, w in bits:
        box(s, bx, by, w, 0.7, label, fill=LBLUE, size=12)
        bx += w
    line(s, ch_x, y + h, 0.4, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)
    line(s, ch_x + ch_w, y + h, bx, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)

    # Initial Portion expansion (bits)
    ip_x, ip_w = pos["Initial Portion"]
    text(s, 8.6, 2.65, 4.4, 0.35, "Initial Portion: 8 bits", size=14, bold=True,
         color=NAVY)
    ibits = [("XHP\n1", 0.8), ("RxPP\n1", 0.85), ("MD\n1", 0.7), ("SN\n3", 0.8),
             ("LLID\n2", 0.85)]
    ix0 = ix = 8.6
    for label, w in ibits:
        box(s, ix, by, w, 0.7, label, fill=GREEN, size=12)
        ix += w
    line(s, ip_x, y + h, ix0, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)
    line(s, ip_x + ip_w, y + h, ix, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)

    text(s, 0.4, 3.85, 12.5, 0.3,
         "HPA-A = HPA[39:24];  RI = 0: short format, RI = 1..5: HDT2..HDT7.5;  "
         "PFI selects PF0 / PF1;  MD bit carries CIE on a CIS",
         size=12, color=DGREY)

    text(s, 0.4, 4.35, 12.5, 2.9, [
        ("Short format: Control Header only (ACL empty PDU, CIS Null PDU), LEN = 8.",
         {}),
        ("Maximum emulated payload: 242 = 255 - 13 octets (LEN is 8-bit; 13 = Control "
         "Header 8 + Initial Portion 1 + CRC-32 4).", {"space": 6}),
        ("251-octet LL PDUs are fragmented into 242 + 9.", {"space": 6}),
        ("HEC-C protects the Control Header; CRC-32 covers the PDU Header Zone + payload "
         "(software, radio_hdt.c); nRF CRC-24 remains enabled on the radio.", {"space": 6}),
        ("Not emulated: FEC, puncturing, HDT preamble and STS.",
         {"space": 6, "color": RED}),
    ], size=15)


def slide_timeline(prs):
    s = new_slide(prs, "Connection event timeline: emulated HDT (full duplex)")
    x0, sc = 1.3, 0.00335  # inches per microsecond
    yc, yp, bh = 1.7, 2.55, 0.5
    text(s, 0.3, yc, 1.0, bh, "C TX", size=14, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    text(s, 0.3, yp, 1.0, bh, "P TX", size=14, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    tifs = 150
    seq = [("C", 1064, "HDT 242 (1064 us)"), ("P", 1064, "HDT 242 (1064 us)"),
           ("C", 132, "HDT 9\n132"), ("P", 132, "HDT 9\n132"), ("gap", 260, ""),
           ("C", 76, "short\n76"), ("P", 76, "short\n76")]
    t = 0
    ticks = [0]
    for i, (who, d, lab) in enumerate(seq):
        x = x0 + t * sc
        if who == "gap":
            text(s, x, yc + 0.35, d * sc, 0.5, "...", size=20, bold=True,
                 align=PP_ALIGN.CENTER)
            t += d
            continue
        yy = yc if who == "C" else yp
        fill = LBLUE if d > 80 else GREY
        if d > 500:
            box(s, x, yy, d * sc, bh, lab, fill=fill, size=12)
        else:
            box(s, x, yy, d * sc, bh, "", fill=fill)
            ly = yy - 0.5 if who == "C" else yy + bh
            text(s, x - 0.3, ly, d * sc + 0.6, 0.5, lab, size=12,
                 align=PP_ALIGN.CENTER)
        t += d
        ticks.append(t)
        nxt = seq[i + 1][0] if i + 1 < len(seq) else None
        if nxt in ("C", "P"):
            text(s, x0 + t * sc - 0.15, yc + bh + 0.03, tifs * sc + 0.3, 0.3, "150",
                 size=12, color=RED, align=PP_ALIGN.CENTER)
            t += tifs
            ticks.append(t)
    # axis
    ay = 3.6
    line(s, x0, ay, x0 + t * sc + 0.3, ay, color=DGREY, width=1)
    text(s, x0 + t * sc + 0.35, ay - 0.15, 0.6, 0.3, "us", size=12, color=DGREY)
    for tk in (0, 1064, 1214, 2278, 2428, 2560):
        line(s, x0 + tk * sc, ay - 0.06, x0 + tk * sc, ay + 0.06, color=DGREY,
             width=1, tail=False)
        text(s, x0 + tk * sc - 0.35, ay + 0.05, 0.7, 0.3, str(tk), size=12,
             color=DGREY, align=PP_ALIGN.CENTER)
    text(s, x0 + 2860 * sc - 0.5, ay + 0.05, 2.5, 0.3, "MD = 0: event closes",
         size=12, color=DGREY)

    text(s, 0.4, 4.15, 6.4, 3.2, [
        ("Air time at 2 Mbps: 4 us per octet", {"bold": True, "color": NAVY}),
        ("HDT full, 242 payload: 2+4+1+1+8+1+242+4+3 = 266 oct = 1064 us",
         {"space": 6}),
        ("HDT fragment, 9 payload: 33 oct = 132 us", {"space": 4}),
        ("HDT short format: 2+4+1+1+8+3 = 19 oct = 76 us", {"space": 4}),
        ("LE 2M, 251 payload: ~1064 us (incl. MIC allowance)", {"space": 4}),
        ("tIFS = 150 us between every TX / RX", {"space": 4}),
    ], size=14)
    text(s, 7.0, 4.15, 6.0, 3.2, [
        ("Measured in bsim (GATT Write, full duplex, 50 ms interval)",
         {"bold": True, "color": NAVY}),
        ("LE 2M: 780800 bps", {"space": 6}),
        ("Emulated HDT: 644160 bps (330 writes / s)", {"space": 4}),
        ("HDT on nRF54L 4 Mbps radio mode: 1073600 bps", {"space": 4}),
        ("Emulated HDT, PF1, 69 octet DL: 673440 bps (PF0: 481190)",
         {"space": 4}),
        ("Fragmentation 251 -> 242 + 9 costs one extra TX / RX pair per PDU "
         "(2 x 132 us + 2 x 150 us).", {"space": 6}),
        ("Real HDT rates and FEC are not modelled; the emulation validates the "
         "procedures and data path, not HDT performance.", {"space": 6, "color": DGREY}),
    ], size=14)


def slide_cpu(prs):
    s = new_slide(prs, "CPU usage in the tIFS window (RX -> TX turnaround)")
    x0, sc = 1.9, 0.052  # inches per microsecond
    text(s, 0.3, 1.0, 12.7, 0.35,
         "Per packet, all work between RX end and TX start must fit in tIFS = 150 us "
         "(TX start is triggered by PPI / DPPI timer started at RX end).",
         size=13, color=DGREY)
    rows = [("Radio", 1.5), ("nRF52 64 MHz", 2.1), ("nRF54L15", 2.7)]
    for lab, yy in rows:
        text(s, 0.3, yy, 1.6, 0.45, lab, size=12, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    box(s, x0, 1.5, 150 * sc, 0.45, "tIFS 150 us (radio idle)", fill=GREY, size=12,
        dash=True, line=DGREY)
    box(s, x0 + 150 * sc, 1.5, 1.4, 0.45, "TX start", fill=GREEN, size=12)

    def blocks(yy, items):
        x = x0
        for lab, d, fill in items:
            box(s, x, yy, d * sc, 0.45, lab if d * sc > 0.9 else "", fill=fill, size=12)
            x += d * sc
        return x

    blocks(2.1, [("ISR overhead", 25, GREY), ("CRC-32 RX", 55, ORANGE),
                 ("", 4, LBLUE), ("", 6, LBLUE), ("CRC-32 TX", 55, ORANGE)])
    blocks(2.7, [("ISR", 12, GREY), ("CRC RX", 27, ORANGE), ("", 2, LBLUE),
                 ("", 3, LBLUE), ("CRC TX", 27, ORANGE)])
    dl = x0 + 150 * sc
    line(s, dl, 1.4, dl, 3.3, color=RED, width=2, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)
    text(s, dl - 2.6, 3.25, 2.6, 0.3, "deadline: tIFS", size=12, color=RED,
         align=PP_ALIGN.RIGHT)
    text(s, x0 + 72 * sc + 0.1, 2.72, 3.5, 0.4, "~70-75 us: OK", size=12,
         color=DGREY, anchor=MSO_ANCHOR.MIDDLE)
    text(s, dl + 0.1, 2.12, 2.4, 0.4, "~140-150 us: at risk", size=12, bold=True,
         color=RED, anchor=MSO_ANCHOR.MIDDLE)
    text(s, 0.3, 3.25, 7.0, 0.3, "Light blue: memcpy RX 242, header / HEC-C + memcpy TX",
         size=12, color=DGREY)

    text(s, 0.3, 3.65, 6.5, 0.35, "ISR path: lll_conn_isr_rx (ACL), CIS isr_rx",
         size=14, bold=True, color=NAVY)
    text(s, 0.3, 4.0, 6.4, 2.6, [
        ("1. radio_hdt_rx_pkt_parse (CIS: lll_hdt_cis_rx_pkt_parse wrapper): HPA-A + HEC-C "
         "check (33-step LFSR, ~1-2 us)", {}),
        ("2. CRC-32 over Header Zone + payload (crc32_ieee_update, nibble "
         "table, ~14 cycles / octet)", {"space": 3}),
        ("3. radio_hdt_rx_payload_copy to node_rx (242)", {"space": 3}),
        ("4. Ack / new data with 3-bit SN / NESN (CIS: mapped to 1-bit SN / NESN)",
         {"space": 3}),
        ("5. radio_hdt_tx_pkt_set (CIS: lll_hdt_cis_tx_pkt_set wrapper): Control Header, "
         "HEC-C, memcpy payload, CRC-32", {"space": 3}),
    ], size=13)
    text(s, 0.3, 6.5, 6.4, 0.95, [
        ("Mitigations: build TX (CRC-32) in prepare / deferred (like "
         "CONFIG_BT_CTLR_TX_DEFER); hardware CRC (nRF54 CRACEN) or 32-bit table; "
         "incremental CRC.", {}),
    ], size=12, color=DGREY)

    text(s, 6.95, 3.65, 6.1, 0.35, "Estimated CPU cost (ESTIMATES, not measured)",
         size=14, bold=True, color=RED)
    table(s, 6.85, 4.0, 6.25, [
        ["Step", "nRF52 64 MHz", "nRF54L15 128 MHz"],
        ["CRC-32 RX, 243 octets", "~55 us", "~27 us"],
        ["memcpy RX 242", "~4 us", "~2 us"],
        ["CRC-32 TX, 243 octets", "~55 us", "~27 us"],
        ["memcpy TX 242 + header / HEC", "~6 us", "~3 us"],
        ["Existing ISR overhead", "~20-30 us", "~10-15 us"],
        ["Total vs 150 us tIFS", "~140-150 us (at risk)", "~70-75 us (OK)"],
    ], [2.35, 2.0, 1.9], size=12, row_h=0.34, hl_last=True)
    text(s, 6.85, 6.75, 6.25, 0.65,
         "bsim models zero CPU time: measure on nrf54l15dk with "
         "CONFIG_BT_CTLR_DEBUG_PINS (GPIO) and the DWT cycle counter.",
         size=12, color=DGREY)


def pending(slide, x, y, label="pending"):
    """Small orange tag marking items not yet implemented in the branch."""
    box(slide, x, y, 0.95, 0.22, label, fill=ORANGE, size=10, line=DGREY)


def slide_pf1_acl_timing(prs):
    s = new_slide(prs, "HDT packet format 1: ACL timing and CPU scheduling")
    text(s, 0.3, 0.92, 12.7, 0.3,
         "One ACL connection event on LE HDT with PF1, Central view, not to scale. "
         "Spec: acks (Rx Portion) and up to 4 payloads (Tx Portion) per packet.",
         size=12, color=DGREY)
    lab_w = 1.5
    for lab, yy in (("C TX", 1.3), ("P TX", 1.98)):
        text(s, 0.3, yy, lab_w, 0.4, lab, size=12, bold=True, anchor=MSO_ANCHOR.MIDDLE)

    pw, ifs = 1.7, 0.45
    xs = [3.1]
    for _ in range(3):
        xs.append(xs[-1] + pw + ifs)
    for i, x in enumerate(xs):
        yy = 1.3 if i % 2 == 0 else 1.98
        box(s, x, yy, pw, 0.4, ("C" if i % 2 == 0 else "P") + " PF1 packet", size=11)
        text(s, x + pw - 0.15, 1.72, ifs + 0.3, 0.24, "150 us", size=10, color=RED,
             align=PP_ALIGN.CENTER)
    text(s, 1.85, 1.72, 1.25, 0.24, "T_IFS:", size=10, color=RED, align=PP_ALIGN.RIGHT)
    ev_end = xs[-1] + pw
    text(s, ev_end + 0.05, 1.98, 1.5, 0.4, "MD = 0:\nevent closes", size=10,
         color=DGREY, anchor=MSO_ANCHOR.MIDDLE)

    # PF1 packet layout
    text(s, 0.3, 2.45, 4.5, 0.26, "PF1 packet layout (octets, not to scale)",
         size=12, bold=True, color=NAVY)
    fields = [("Preamble\n+ AA", 0.85, GREY, False),
              ("Control Header 8\nincl. HEC-C\n2 Mb/s, coding 1/2", 1.6, LBLUE, False),
              ("Initial Portion 1\nXHP RxPP MD\nSN TxPP", 1.25, GREEN, False),
              ("Rx Portion\nRxPayloadMap 1\n4 x 2b RxAck\n+ RxBitmaps", 1.3, GREEN, False),
              ("Tx Portion\nTxPayloadMap 1\n4 x 2b DscType\n+ LL Descriptors", 1.45,
               GREEN, False),
              ("Extended\nHeader", 0.85, GREEN, True),
              ("HEC-P\n24 bit", 0.75, GREEN, False),
              ("Block 1", 0.95, WHITE, False), ("CRC32", 0.65, ORANGE, False),
              ("...", 0.45, WHITE, False),
              ("Block n", 0.95, WHITE, False), ("CRC32", 0.65, ORANGE, False)]
    x, y, h = 0.3, 2.98, 0.82
    pos = []
    for lab, w, fill, dash in fields:
        box(s, x, y, w, h, lab, fill=fill, size=10, dash=dash)
        pos.append((x, w))
        x += w
    hz0, hz1 = pos[2][0], pos[6][0] + pos[6][1]
    pz0, pz1 = pos[7][0], pos[11][0] + pos[11][1]
    for a, b, lab in ((hz0, hz1, "PDU Header Zone"), (pz0, pz1, "Payload Zone")):
        line(s, a, 2.9, b, 2.9, color=NAVY, width=1, head=True)
        text(s, a, 2.66, b - a, 0.24, lab, size=11, bold=True, color=NAVY,
             align=PP_ALIGN.CENTER)

    # LL Descriptor bit fields
    text(s, 0.3, 3.88, 2.2, 0.32, "LL Descriptor\n(2 / 5 / 6 octets), bits:", size=10,
         color=DGREY)
    dx = 2.4
    for lab, w in (("Payload Length 13", 1.3), ("LLID 2", 0.6), ("RFU 1", 0.55),
                   ("Nb 4", 0.5), ("BlockSize 9", 0.95), ("RFU 3", 0.55),
                   ("TxBlockMap 8 / 16", 1.35)):
        box(s, dx, 3.88, w, 0.3, lab, fill=GREEN, size=10)
        dx += w
    text(s, dx + 0.1, 3.86, 13.1 - dx - 0.1, 0.34,
         "Block: 1..16 per payload, BlockSize 32..511; 1..15 octets padded to 16",
         size=10, color=DGREY)

    # CPU lanes, aligned with the air lanes
    ly, uy, ch = 4.3, 4.88, 0.45
    for lab, yy in (("LLL (ISR)", ly), ("ULL / mayfly", uy)):
        text(s, 0.3, yy, lab_w, ch, lab, size=12, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    box(s, 1.85, uy, 1.2, ch, "prepare:\ntx enqueue", fill=LBLUE, size=10)
    for i, x in enumerate(xs):
        end = x + pw
        if i % 2 == 0:
            box(s, end, ly, ifs, ch, "TX\nISR", fill=GREY, size=10)
            box(s, xs[i + 1], ly, pw, ch, "build next TX ahead:\ndescr. + block CRC32",
                fill=ORANGE, size=10)
        else:
            box(s, end, ly, ifs, ch, "RX\nISR", fill=ORANGE, size=10, bold=True)
            if i + 1 < len(xs):
                for y1, y2 in ((1.25, 2.43), (ly - 0.05, ly + ch + 0.05)):
                    line(s, end + ifs, y1, end + ifs, y2, color=RED, width=1,
                         tail=False, dash=MSO_LINE_DASH_STYLE.DASH)
    box(s, ev_end + ifs + 0.05, uy, 13.1 - (ev_end + ifs + 0.05), ch,
        "rx demux,\nack release", fill=LBLUE, size=10)

    text(s, 0.3, 5.45, 6.4, 2.0, [
        ("RX ISR, inside T_IFS (red dashed: next TX starts)",
         {"bold": True, "color": NAVY}),
        ("1. HEC-C check (Control Header), 2. HEC-P check (PDU Header Zone)",
         {"space": 3}),
        ("3. CRC32 check per received block (bad block: only it is nacked)",
         {"space": 2}),
        ("4. Parse Rx Portion (acks of our blocks) and Tx Portion (descriptors)",
         {"space": 2}),
        ("5. Payload window update; patch Rx Portion of the prepared TX, recompute "
         "HEC-P", {"space": 2}),
    ], size=12)
    text(s, 6.85, 5.45, 6.2, 2.0, [
        ("Scheduling", {"bold": True, "color": NAVY}),
        ("Payload window up to 4 payloads (HDT Config), 1..16 blocks per payload, "
         "BlockSize 32..511 octets.", {"space": 3}),
        ("Implemented: next TX (block CRC-32s) built in the RX ISR within T_IFS as for "
         "PF0, Central first TX in prepare; ULL tx enqueue / rx demux between events.",
         {"space": 2}),
        ("Emulation: the nRF 2M radio LENGTH field limits an emulated packet to 255 "
         "octets. Implemented: one block per Tx payload, no Rx Portion sent (NESN acks).",
         {"space": 2, "color": DGREY}),
    ], size=12)


def slide_pf1_cig_timing(prs):
    s = new_slide(prs, "HDT packet format 1: CIG timing and CPU scheduling")
    text(s, 0.3, 0.92, 12.7, 0.3,
         "One ISO interval, CIG with 2 CISes, sequential arrangement, NSE = 2, "
         "Central view, not to scale. Interleaved: CIS1 SE1, CIS2 SE1, CIS1 SE2, ...",
         size=12, color=DGREY)
    rows = {"C TX": 1.75, "P TX": 2.43, "LLL (ISR)": 3.05, "ULL": 3.63}
    for lab, yy in rows.items():
        text(s, 0.3, yy, 1.3, 0.45, lab, size=12, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    cw, ifs, gap = 0.65, 0.3, 0.4
    se_w = cw + ifs + cw + gap
    x0 = 2.25
    ly, uy, ch = rows["LLL (ISR)"], rows["ULL"], 0.45
    box(s, 1.6, ly, x0 - 1.6, ch, "CIS\nprep", fill=GREY, size=10)
    box(s, 1.6, uy, x0 - 1.6, ch, "ISO-AL\ntx", fill=LBLUE, size=10)
    for i in range(4):
        cis = 1 if i < 2 else 2
        fill = LBLUE if cis == 1 else GREEN
        x = x0 + i * se_w
        text(s, x, 1.42, cw * 2 + ifs, 0.28, "CIS%d SE%d" % (cis, i % 2 + 1), size=11,
             bold=True, color=NAVY, align=PP_ALIGN.CENTER)
        box(s, x, 1.75, cw, 0.4, "PF1", fill=fill, size=10)
        box(s, x + cw + ifs, 2.43, cw, 0.4, "PF1", fill=fill, size=10)
        text(s, x + cw - 0.1, 2.16, ifs + 0.2, 0.24, "150", size=10, color=RED,
             align=PP_ALIGN.CENTER)
        box(s, x + cw + ifs, ly, cw, ch, "TX build\nnext SE", fill=ORANGE, size=10)
        box(s, x + 2 * cw + ifs, ly, gap, ch, "RX\nISR", fill=ORANGE, size=10,
            bold=True)
    # ACL event placed in the ISO interval gap
    ax = x0 + 4 * se_w + 0.15
    text(s, ax, 1.42, 1.3, 0.28, "ACL event", size=11, bold=True, color=DGREY,
         align=PP_ALIGN.CENTER)
    box(s, ax, 1.75, 0.5, 0.4, "", fill=GREY)
    box(s, ax + 0.7, 2.43, 0.5, 0.4, "", fill=GREY)
    box(s, ax + 0.5, ly, 0.2, ch, "", fill=GREY)
    box(s, ax + 1.2, ly, 0.3, ch, "", fill=GREY)
    box(s, x0 + 4 * se_w, uy, 12.0 - (x0 + 4 * se_w) - 0.05, ch,
        "ISO-AL / datapath", fill=LBLUE, size=10)
    nx = 12.0
    box(s, nx - 0.4, ly, 0.4, ch, "prep", fill=GREY, size=10)
    box(s, nx, 1.75, cw, 0.4, "PF1", fill=LBLUE, size=10)
    text(s, nx - 0.2, 1.42, 1.2, 0.28, "CIS1 SE1", size=11, bold=True, color=NAVY,
         align=PP_ALIGN.CENTER)

    ay = 4.3
    line(s, 1.6, ay, 13.0, ay, color=DGREY, width=1)
    for tx, lab in ((x0, "CIG anchor"), (nx, "next CIG anchor")):
        line(s, tx, 1.7, tx, ay + 0.08, color=NAVY, width=1, tail=False,
             dash=MSO_LINE_DASH_STYLE.DASH)
        text(s, tx - 0.9, ay + 0.08, 1.8, 0.26, lab, size=10, color=DGREY,
             align=PP_ALIGN.CENTER)
    line(s, x0, ay + 0.48, nx, ay + 0.48, color=NAVY, width=1, head=True)
    text(s, x0 + 3.0, ay + 0.5, 4.0, 0.26, "ISO_Interval", size=11, bold=True,
         color=NAVY, align=PP_ALIGN.CENTER)

    text(s, 0.3, 5.15, 6.4, 2.3, [
        ("Per subevent (PF1)", {"bold": True, "color": NAVY}),
        ("Central TX / T_IFS / Peripheral TX, each a PF1 packet carrying up to Max "
         "CIS Tx / Rx payload window payloads (HDT Config).", {"space": 3}),
        ("Cumulative NESN acks the payloads of a packet (no Rx Portion sent); unacked "
         "payloads are retried in later subevents until the Flush Timeout.", {"space": 2}),
        ("Peripheral: RX ISR (HEC-C, HEC-P, block CRCs, Rx / Tx Portion) must end "
         "within T_IFS; its TX is built in the same ISR.", {"space": 2}),
    ], size=12)
    text(s, 6.85, 5.15, 6.2, 2.3, [
        ("CPU", {"bold": True, "color": NAVY}),
        ("CIS prepare: channel (id = HPA[39:24] ^ HPA[15:0]), AA = HPA, TX build "
         "for SE1.", {"space": 3}),
        ("RX ISR: ack, enqueue extra payloads, build the next subevent TX "
         "(lll_hdt_cis_tx_pkt_set).", {"space": 2}),
        ("ACL event is scheduled in the ISO interval gap when its anchor falls "
         "there; ULL ISO-AL / datapath (SDU fragmentation, flush, rx PDU to HCI) "
         "runs between radio events.", {"space": 2}),
        ("PF1 on CIS: payloads of the CIS event that fit the PF0 length of "
         "Max_PDU; subevent length unchanged.",
         {"space": 2, "color": DGREY}),
    ], size=12)


def slide_pf1_extra_payloads(prs):
    s = new_slide(prs, "HDT packet format 1: extra payloads on air (CIS, BN = 2)")
    text(s, 0.3, 0.92, 12.7, 0.3,
         "One CIS, Central to Peripheral, ISO_Interval 10 ms, SDU_Interval 5 ms, BN 2, "
         "NSE 2, Max_PDU 200, as in cis.hdt_pf1_mixed_sdu. Not to scale.",
         size=12, color=DGREY)
    lanes = ["Host / HCI (C)", "ULL ISO-AL (C)", "LLL (C)", "C TX", "P TX", "LLL (P)",
             "ULL / HCI (P)"]
    y0, lh, ch = 1.62, 0.44, 0.38
    ly = {lab: y0 + i * lh for i, lab in enumerate(lanes)}
    for lab, yy in ly.items():
        text(s, 0.3, yy, 1.5, ch, lab, size=11, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    ev = (3.0, 7.6)
    se_w, ifs = 1.9, 0.2
    y_end = ly[lanes[-1]] + ch + 0.04
    for tx, lab in ((ev[0], "event k anchor"), (ev[1], "event k+1 anchor"),
                    (12.2, "event k+2 anchor")):
        line(s, tx, 1.25, tx, y_end, color=NAVY, width=1, tail=False,
             dash=MSO_LINE_DASH_STYLE.DASH)
    text(s, ev[0], 1.25, 2 * se_w, 0.3, "CIS event k: n, n+1 fit, PF1 in SE1",
         size=11, bold=True, color=NAVY, align=PP_ALIGN.CENTER)
    text(s, ev[1], 1.25, 2 * se_w, 0.3, "CIS event k+1: n+3 does not fit, PF0",
         size=11, bold=True, color=RED, align=PP_ALIGN.CENTER)

    def b(lane, x0, x1, lab, fill=LBLUE, **kw):
        box(s, x0, ly[lane], x1 - x0, ch, lab, fill=fill, size=9, **kw)

    # Event k: payloads n and n+1 (60 octets each) in one PF1 packet
    b("Host / HCI (C)", 1.85, 2.95, "SDU n, n+1 (60)")
    b("ULL ISO-AL (C)", 1.85, 2.95, "payloads n, n+1")
    b("LLL (C)", 1.85, 2.95, "prepare:\nPF1, cnt 2", fill=ORANGE)
    c0 = ev[0]
    b("C TX", c0, c0 + 1.0, "PF1 [n | n+1]", fill=GREEN, bold=True)
    b("P TX", c0 + 1.0 + ifs, c0 + 1.5 + ifs, "ack 2", fill=GREEN)
    b("LLL (P)", c0 + 1.0, c0 + 2.2, "RX ISR: 2 new,\nenqueue n+1", fill=ORANGE)
    b("LLL (C)", c0 + 1.5 + ifs, c0 + 2.9, "RX ISR: acks 2,\nbn_curr + 2, CIE",
      fill=ORANGE)
    b("C TX", c0 + se_w, c0 + 2 * se_w, "SE2 not used (CIE)", fill=None, dash=True,
      color=DGREY)
    b("ULL / HCI (P)", c0 + 2.3, c0 + 3.7, "ISO-AL rx: SDU n, n+1")

    # Event k+1: payloads n+2 (60) and n+3 (200) do not fit together
    b("Host / HCI (C)", 6.85, 7.55, "SDU n+2,\nn+3 (200)")
    b("ULL ISO-AL (C)", 6.85, 7.55, "payloads\nn+2, n+3")
    b("LLL (C)", 6.85, 7.55, "prep: PF0", fill=ORANGE)
    c1 = ev[1]
    b("C TX", c1, c1 + 0.5, "PF0 n+2", fill=LBLUE)
    b("P TX", c1 + 0.5 + ifs, c1 + 1.0 + ifs, "ack")
    b("LLL (C)", c1 + 1.0 + ifs, c1 + se_w, "RX ISR, TX\nbuild SE2", fill=ORANGE)
    b("C TX", c1 + se_w, c1 + se_w + 1.3, "PF0 n+3 (200)", fill=LBLUE)
    b("P TX", c1 + se_w + 1.3 + ifs, c1 + se_w + 1.8 + ifs, "ack")
    b("LLL (P)", c1 + 0.5, c1 + 1.2, "RX ISR", fill=ORANGE)
    b("LLL (P)", c1 + se_w + 1.3, c1 + se_w + 2.0, "RX ISR", fill=ORANGE)
    b("ULL / HCI (P)", c1 + 1.0, c1 + 2.4, "SDU n+2")
    b("ULL / HCI (P)", c1 + se_w + 2.0, 13.0, "SDU n+3")

    # PDU structure of the PF1 packet in event k
    py = 5.02
    text(s, 0.3, py - 0.3, 9.0, 0.28,
         "PF1 packet of event k SE1 (octets, not to scale)", size=12, bold=True,
         color=NAVY)
    fields = [("Preamble\n+ AA", 0.8, GREY), ("Control Hdr\n8, HEC-C", 1.05, LBLUE),
              ("Initial 1\nSN = n", 0.85, GREEN), ("TxPayload\nMap", 0.85, GREEN),
              ("LL Dsc n\nlen 60", 0.85, GREEN), ("LL Dsc n+1\nlen 60", 0.95, GREEN),
              ("HEC-P\n24 bit", 0.7, GREEN), ("Block n\n60", 0.9, WHITE),
              ("CRC32", 0.6, ORANGE), ("Block n+1\n60", 0.9, WHITE),
              ("CRC32", 0.6, ORANGE)]
    x = 0.3
    for lab, w, fill in fields:
        box(s, x, py, w, 0.55, lab, fill=fill, size=9)
        x += w
    text(s, x + 0.1, py - 0.05, 13.0 - x - 0.1, 0.7, [
        ("Fits: PF1 length <= PF0 length with Max_PDU (200), subevent unchanged.",
         {"color": BLACK}),
        ("Event k+1: n+2 (60) + n+3 (200) is longer, one payload per packet.",
         {"color": RED}),
    ], size=10)

    text(s, 0.3, 5.65, 6.4, 1.8, [
        ("Scheduling", {"bold": True, "color": NAVY}),
        ("Prepare builds SE1 with payload bn_curr and, while it fits, the next "
         "payloads of the event up to the Payload Window Size.", {"space": 3}),
        ("Cumulative NESN acks both: bn_curr + 2, CIE closes the event and SE2 is "
         "not used.", {"space": 2}),
        ("Not fitting: PF0, the second payload is sent in the next subevent as "
         "with BN payloads in NSE subevents.", {"space": 2}),
    ], size=11)
    text(s, 6.85, 5.65, 6.2, 1.8, [
        ("Execution contexts", {"bold": True, "color": NAVY}),
        ("Host thread: SDUs over HCI. ULL mayfly: ISO-AL fragmentation into "
         "payloads per payload number.", {"space": 3}),
        ("LLL prepare / RX ISR (C): lll_hdt_cis_tx_pkt_set builds the next TX; ack "
         "extra advances SN and bn_curr.", {"space": 2}),
        ("RX ISR (P): parse in T_IFS, first payload as the CIS PDU, rx extra "
         "payloads enqueued, one Rx buffer each; ULL ISO-AL reassembles to HCI.",
         {"space": 2}),
    ], size=11)


def _msc_frame(s):
    lanes = {"CH": 0.95, "CC": 4.3, "AIR": 6.67, "PC": 9.05, "PH": 12.4}
    names = {"CH": "Central Host", "CC": "Central Controller", "AIR": "(air)",
             "PC": "Peripheral Controller", "PH": "Peripheral Host"}
    top, bottom = 1.0, 6.65
    for k, x in lanes.items():
        if k == "AIR":
            text(s, x - 0.6, top, 1.2, 0.35, names[k], size=12, color=DGREY,
                 align=PP_ALIGN.CENTER)
            line(s, x, top + 0.4, x, bottom, color=RGBColor(0xAA, 0xAA, 0xAA),
                 width=0.75, tail=False, dash=MSO_LINE_DASH_STYLE.DASH)
            continue
        box(s, x - 0.85, top, 1.7, 0.4, names[k], fill=LBLUE, size=12, bold=True)
        line(s, x, top + 0.4, x, bottom, color=DGREY, width=1, tail=False)
    y = [1.5]

    def arrow(a, b, label, both=False, lines_=1, size=12):
        x1, x2 = lanes[a], lanes[b]
        lh = 0.22 * lines_
        text(s, min(x1, x2) + 0.05, y[0], abs(x2 - x1) - 0.1, lh, label.split("\n"),
             size=size, align=PP_ALIGN.CENTER)
        line(s, x1, y[0] + lh + 0.02, x2, y[0] + lh + 0.02, head=both)

    def step(dy):
        y[0] += dy

    def note(a, b, label, fill=GREY, h=0.28, dash=False, size=12):
        x1, x2 = lanes[a], lanes[b]
        box(s, x1 - 0.1, y[0], x2 - x1 + 0.2, h, label, fill=fill, size=size,
            line=DGREY, dash=dash)

    return lanes, y, arrow, step, note


def slide_pf1_acl_msc(prs):
    s = new_slide(prs, "Attaining HDT packet format 1 on ACL: message sequence")
    lanes, y, arrow, step, note = _msc_frame(s)

    arrow("CH", "CC", "HCI_LE_Set_HDT_Default_Parameters", size=11)
    arrow("PH", "PC", "HCI_LE_Set_HDT_Default_Parameters", size=11)
    note("CC", "PC", "(0x00BC) Preferred_Packet_Format = PF1 on both sides",
         fill=None, size=11)
    step(0.32)
    note("CC", "PC", "Connection created (LE 1M / 2M)")
    step(0.33)
    arrow("CC", "PC", "LL_FEATURE_REQ / RSP: page 0, bit 63 Extended Feature Set",
          both=True, size=10)
    step(0.31)
    arrow("CC", "PC", "LL_FEATURE_EXT_REQ / RSP: page 1, bit 77 HDT, "
          "bit 82 HDT PF1", both=True, size=10)
    step(0.31)
    arrow("CC", "PC", "LL_HDT_CONFIG_REQ / RSP: payload windows, ACL_RX_Rates,\n"
          "Max_ACL_RX_Octets_Per_Packet", both=True, lines_=2, size=10)
    step(0.53)
    note("CC", "PC", "LL_ENC_REQ / RSP, LL_START_ENC: required, omitted here", dash=True, size=10)
    step(0.33)
    arrow("CC", "PC", "LL_LENGTH_REQ / RSP [v2], PHY_S = 1 (HDT data length)",
          both=True, size=10)
    step(0.31)
    arrow("CH", "CC", "HCI_LE_Set_PHY: TX / RX_PHYs bit 4 HDT,\n"
          "PHY_Options bits 8..9 = 2 (PF1)", lines_=2, size=11)
    step(0.53)
    arrow("CC", "PC", "LL_PHY_REQ / LL_PHY_RSP (bit 4 HDT)", both=True)
    step(0.31)
    arrow("CC", "PC", "LL_PHY_UPDATE_IND [v2]: HDT, Instant, 40-bit HPA")
    step(0.33)
    note("CC", "PC", "At Instant: switch to HDT, AA = HPA[31:0], PF1", fill=GREEN)
    step(0.33)
    arrow("CC", "CH", "HCI_LE_PHY_Update_Complete (0x05)", size=11)
    arrow("PC", "PH", "HCI_LE_PHY_Update_Complete (0x05)", size=11)
    step(0.33)
    arrow("CH", "CC", "HCI ACL Data", size=11)
    arrow("CC", "PC", "LL HDT PF1 data packets", both=True)
    arrow("PC", "PH", "HCI ACL Data", size=11)

    text(s, 0.4, 6.75, 12.5, 0.65, [
        ("Optional for testing: HCI_LE_Set_HDT_Parameters_Test (0x00BD) may force PF1 / "
         "PHY INT. Dashed: required by the spec, omitted in this emulation.",
         {"size": 12, "color": DGREY}),
        ("Implemented: HCI_LE_Set_PHY queues the feature, HDT Config and Length [v2] "
         "exchanges; HCI_LE_Set_HDT_Parameters_Test is not implemented.",
         {"size": 12, "color": DGREY}),
    ])


def slide_pf1_cig_msc(prs):
    s = new_slide(prs, "Attaining HDT packet format 1 on a CIG: message sequence")
    lanes, y, arrow, step, note = _msc_frame(s)

    note("CH", "PH", "Prerequisites as on ACL: feature exchange (bit 77 HDT, bit 82 PF1), "
         "LL_HDT_CONFIG_REQ / RSP with Max CIS Tx / Rx payload window sizes", size=11)
    step(0.38)
    arrow("CH", "CC", "HCI_LE_Set_CIG_Parameters [v2]\n"
          "(0x00B3): windows, format", lines_=2, size=11)
    pending(s, lanes["CC"] + 0.15, y[0] + 0.1, "v2: pending")
    step(0.53)
    arrow("CH", "CC", "HCI_LE_Create_CIS", size=11)
    box(s, lanes["CC"] + 0.15, y[0] + 0.0, 1.9, 0.27, "Generate unique HPA",
        fill=GREEN, size=11, line=DGREY)
    step(0.35)
    arrow("CC", "PC", "LL_CIS_REQ [v2]: HDT, Rates, Payload Windows,\n"
          "MIC_Length 0 (PF1 chosen per packet)", lines_=2, size=11)
    step(0.53)
    arrow("PC", "PH", "HCI_LE_CIS_Request", size=11)
    step(0.31)
    arrow("PH", "PC", "HCI_LE_Accept_CIS_Request", size=11)
    step(0.31)
    arrow("PC", "CC", "LL_CIS_RSP")
    step(0.31)
    arrow("CC", "PC", "LL_CIS_IND [v2]: AA = HPA[31:0], PCA-H = HPA[39:32]")
    step(0.35)
    note("CC", "PC", "At CIS anchor: CIS on HDT with PF1 packets", fill=GREEN)
    step(0.35)
    arrow("CC", "CH", "HCI_LE_CIS_Established [v3]", size=11)
    arrow("PC", "PH", "HCI_LE_CIS_Established [v3]", size=11)
    pending(s, lanes["AIR"] - 0.475, y[0] - 0.02, "v3: pending")
    step(0.35)
    arrow("CH", "CC", "HCI ISO Data", size=11)
    arrow("CC", "PC", "ISO data, HDT PF1 packets", both=True)
    arrow("PC", "PH", "HCI ISO Data", size=11)

    text(s, 0.4, 6.75, 12.5, 0.65, [
        ("Implemented today: HCI_LE_Set_CIG_Parameters with PHY bit 4, LL_CIS_REQ / IND "
         "[v2] with payload windows 2..4, PF1 per packet, CIS_Established with PHY 0x05.",
         {"size": 12, "color": DGREY}),
        ("Orange: not implemented in the Zephyr branch yet.",
         {"size": 12, "color": DGREY}),
    ])


def slide_big_msc(prs):
    s = new_slide(prs, "BIG on LE HDT: message sequence (Broadcaster and Synchronized Receiver)")
    lanes = {"CH": 0.95, "CC": 4.3, "AIR": 6.67, "PC": 9.05, "PH": 12.4}
    names = {"CH": "Broadcaster Host", "CC": "Broadcaster Ctlr", "AIR": "(air)",
             "PC": "Receiver Ctlr", "PH": "Receiver Host"}
    top, bottom = 1.0, 6.6
    for k, x in lanes.items():
        if k == "AIR":
            text(s, x - 0.6, top, 1.2, 0.35, names[k], size=12, color=DGREY,
                 align=PP_ALIGN.CENTER)
            line(s, x, top + 0.4, x, bottom, color=RGBColor(0xAA, 0xAA, 0xAA),
                 width=0.75, tail=False, dash=MSO_LINE_DASH_STYLE.DASH)
            continue
        box(s, x - 0.85, top, 1.7, 0.4, names[k], fill=LBLUE, size=12, bold=True)
        line(s, x, top + 0.4, x, bottom, color=DGREY, width=1, tail=False)
    y = [1.55]

    def arrow(a, b, label, both=False, lines_=1, size=12):
        x1, x2 = lanes[a], lanes[b]
        lh = 0.24 * lines_
        text(s, min(x1, x2) + 0.05, y[0], abs(x2 - x1) - 0.1, lh, label.split("\n"),
             size=size, align=PP_ALIGN.CENTER)
        line(s, x1, y[0] + lh + 0.02, x2, y[0] + lh + 0.02, head=both)

    def step(dy):
        y[0] += dy

    def note(a, b, label, fill=GREY, h=0.3, size=12):
        x1, x2 = lanes[a], lanes[b]
        box(s, x1 - 0.1, y[0], x2 - x1 + 0.2, h, label, fill=fill, size=size,
            line=DGREY)

    note("CC", "PC", "Extended and periodic advertising (LE 1M / 2M), Receiver "
         "synchronized to the PA train", size=11)
    step(0.38)
    arrow("CH", "CC", "HCI_LE_Create_BIG: PHY bit 4 HDT,\nEncryption = 0", lines_=2,
          size=11)
    box(s, lanes["CC"] + 0.15, y[0] + 0.02, 2.05, 0.46, "Random Seed HPA\n"
        "HDT4 if radio has it, else HDT2", fill=GREEN, size=10, line=DGREY)
    step(0.56)
    arrow("CC", "CH", "HCI_LE_Create_BIG_Complete (PHY 0x05)", size=11)
    step(0.34)
    arrow("CC", "PC", "AUX_SYNC_IND + BIGInfo: PHY = 4 (HDT), SeedAccessAddress =\n"
          "SHPA[39:24] | SHPA[15:0], Max_PDU <= 242", lines_=2, size=11)
    step(0.56)
    arrow("PC", "PH", "HCI_LE_BIGInfo_Advertising_Report (PHY 0x05)", size=11)
    step(0.34)
    arrow("PH", "PC", "HCI_LE_BIG_Create_Sync", size=11)
    box(s, lanes["PC"] - 2.25, y[0] + 0.02, 2.1, 0.46, "SHPA from BIGInfo,\n"
        "BIS HPA per BIS", fill=GREEN, size=10, line=DGREY)
    step(0.56)
    note("CC", "PC", "BIS PDUs, BIG Control PDUs: HDT PF0, AA = HPA[31:0], CSSN / "
         "CSTF in Initial Portion", fill=GREEN, size=11)
    step(0.38)
    arrow("PC", "PH", "HCI_LE_BIG_Sync_Established", size=11)
    step(0.34)
    arrow("CH", "CC", "HCI ISO Data", size=11)
    arrow("CC", "PC", "BIS data, HDT PF0 (one PDU per subevent)")
    arrow("PC", "PH", "HCI ISO Data", size=11)

    text(s, 0.4, 6.7, 12.5, 0.75, [
        ("BIS HPA = SHPA ^ (BIS diversifier word << 8); channel identifier = "
         "HPA[39:24] ^ HPA[15:0]. Encrypted BIGs on HDT are not supported.",
         {"size": 12, "color": DGREY}),
        ("bsim: bap_broadcast_source overlay-hdt.conf to bap_broadcast_sink "
         "(broadcast_audio_hdt.sh). HDT2 and HDT4 Broadcasters do not interoperate.",
         {"size": 12, "color": DGREY}),
    ])


def slide_big_packet(prs):
    s = new_slide(prs, "BIS packet format on LE HDT as emulated (PF0, no Rx Portion)")
    fields = [("Preamble\n2", 0.95, GREY), ("AA\n4", 1.15, GREY), ("S0\n1", 0.6, GREY),
              ("LEN\n1", 0.7, GREY), ("Control Header\n8", 2.1, LBLUE),
              ("Initial Portion\n1", 1.5, GREEN), ("Payload\n0..242", 2.2, WHITE),
              ("CRC-32\n4", 1.0, GREEN), ("nRF CRC-24\n3", 1.3, GREY)]
    x, y, h = 0.4, 1.1, 0.75
    pos = {}
    for label, w, fill in fields:
        box(s, x, y, w, h, label, fill=fill, size=13)
        pos[label.split("\n")[0]] = (x, w)
        x += w
    text(s, pos["AA"][0], y + h, pos["AA"][1], 0.3, "= HPA[31:0]", size=12,
         color=DGREY, align=PP_ALIGN.CENTER)
    ch_x, ch_w = pos["Control Header"]
    text(s, 0.4, 2.3, 6, 0.35, "Control Header (as ACL / CIS)", size=14, bold=True,
         color=NAVY)
    bits = [("HPA-A\n16", 1.6), ("NESN\n3", 0.75), ("PFI\n1", 0.6), ("RI\n3", 0.6),
            ("RFU\n1", 0.6), ("PDU Ctrl\n9", 1.0), ("HEC-C\n24", 1.75), ("pad\n7", 0.7)]
    bx, by = 0.4, 2.7
    for label, w in bits:
        box(s, bx, by, w, 0.7, label, fill=LBLUE, size=12)
        bx += w
    line(s, ch_x, y + h, 0.4, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)
    line(s, ch_x + ch_w, y + h, bx, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)
    ip_x, ip_w = pos["Initial Portion"]
    text(s, 8.6, 2.3, 4.4, 0.35, "Initial Portion (BIS)", size=14, bold=True,
         color=NAVY)
    ibits = [("XHP\n1", 0.8), ("CSSN\n3", 0.9), ("CSTF\n1", 0.8), ("LLID\n2", 0.85),
             ("RFU\n1", 0.7)]
    ix0 = ix = 8.6
    for label, w in ibits:
        box(s, ix, by, w, 0.7, label, fill=GREEN, size=12)
        ix += w
    line(s, ip_x, y + h, ix0, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)
    line(s, ip_x + ip_w, y + h, ix, by, color=DGREY, width=0.75, tail=False,
         dash=MSO_LINE_DASH_STYLE.DASH)

    table(s, 0.4, 3.75, 7.4, [
        ["Field", "BIS on HDT (emulated)"],
        ["Access Address", "BIS HPA[31:0], HPA = SHPA ^ (diversifier << 8)"],
        ["HPA-A (HEC-C check)", "HPA[39:24]"],
        ["RI", "1 = HDT2 (LE 2M mode), 3 = HDT4 (Nordic 4M mode)"],
        ["PFI", "0 (PF0); PF1 not used on BIS"],
        ["NESN", "0 (no acknowledgment on BIS)"],
        ["CRC init", "from SeedAccessAddress as on legacy BIS"],
        ["BIG Control PDU", "same format, LLID control"],
    ], [2.3, 5.1], size=12, row_h=0.34)
    text(s, 8.1, 3.75, 4.9, 3.6, [
        ("Payload length", {"bold": True, "color": NAVY}),
        ("Max_PDU is limited to 242 (8-bit nRF LENGTH minus 13). BIGInfo with a "
         "larger Max_PDU on HDT is ignored by the Receiver.", {"space": 4}),
        ("Not emulated", {"bold": True, "color": RED, "space": 10}),
        ("HDT preamble, training sequences, FEC, PSK / QAM waveform; encryption "
         "(MIC) on HDT.", {"space": 4}),
        ("Radio HAL", {"bold": True, "color": NAVY, "space": 10}),
        ("radio_hdt_tx_pkt_set / radio_hdt_rx_pkt_parse build and parse this packet; "
         "BIS, CIS and ACL LLL share them.", {"space": 4}),
    ], size=13)


def slide_big_timing(prs):
    s = new_slide(prs, "BIG on LE HDT: timing and CPU scheduling")
    text(s, 0.3, 0.92, 12.7, 0.3,
         "One ISO interval, BIG with 2 BIS, interleaved, NSE = 2, BIG Control "
         "subevent when needed, not to scale.", size=12, color=DGREY)
    rows = {"Broadcaster TX": 1.75, "Receiver RX": 2.43, "LLL (ISR)": 3.05,
            "ULL": 3.63}
    for lab, yy in rows.items():
        text(s, 0.2, yy, 1.6, 0.45, lab, size=12, bold=True, anchor=MSO_ANCHOR.MIDDLE)
    x0, w, g = 2.25, 0.95, 0.35
    ly, uy, ch = rows["LLL (ISR)"], rows["ULL"], 0.45
    box(s, 1.75, ly, x0 - 1.75, ch, "BIG\nprep", fill=GREY, size=10)
    box(s, 1.75, uy, x0 - 1.75, ch, "ISO-AL\ntx", fill=LBLUE, size=10)
    labs = ["BIS1 SE1", "BIS2 SE1", "BIS1 SE2", "BIS2 SE2", "Ctrl"]
    for i, lab in enumerate(labs):
        x = x0 + i * (w + g)
        fill = LBLUE if lab.startswith("BIS1") else GREEN if lab.startswith("BIS2") \
            else ORANGE
        text(s, x - 0.1, 1.42, w + 0.2, 0.28, lab, size=11, bold=True, color=NAVY,
             align=PP_ALIGN.CENTER)
        box(s, x, 1.75, w, 0.4, "PF0", fill=fill, size=10)
        box(s, x, 2.43, w, 0.4, "PF0", fill=fill, size=10, dash=True, line=DGREY)
        box(s, x + w, ly, g, ch, "ISR", fill=ORANGE, size=9)
    xe = x0 + len(labs) * (w + g)
    box(s, xe, uy, 12.0 - xe, ch, "ISO-AL / datapath, PA / ACL events", fill=LBLUE,
        size=10)
    nx = 12.0
    box(s, nx - 0.4, ly, 0.4, ch, "prep", fill=GREY, size=10)
    box(s, nx, 1.75, w, 0.4, "PF0", fill=LBLUE, size=10)
    ay = 4.3
    line(s, 1.75, ay, 13.0, ay, color=DGREY, width=1)
    for tx, lab in ((x0, "BIG anchor"), (nx, "next BIG anchor")):
        line(s, tx, 1.7, tx, ay + 0.08, color=NAVY, width=1, tail=False,
             dash=MSO_LINE_DASH_STYLE.DASH)
        text(s, tx - 0.9, ay + 0.08, 1.8, 0.26, lab, size=10, color=DGREY,
             align=PP_ALIGN.CENTER)
    line(s, x0, ay + 0.48, nx, ay + 0.48, color=NAVY, width=1, head=True)
    text(s, x0 + 3.0, ay + 0.5, 4.0, 0.26, "ISO_Interval", size=11, bold=True,
         color=NAVY, align=PP_ALIGN.CENTER)
    text(s, 0.3, 5.15, 6.4, 2.3, [
        ("Per subevent", {"bold": True, "color": NAVY}),
        ("Broadcaster: one HDT PF0 packet per subevent, no T_IFS response; Sub_Interval "
         "and BIS_Spacing from the HDT packet air time (HDT2: 4 us per octet).",
         {"space": 3}),
        ("Receiver: radio Rx on the BIS HPA; RX ISR checks HPA-A, HEC-C, CRC-32, then "
         "copies the payload into the ISO Rx PDU (or BIG Control buffer).",
         {"space": 2}),
    ], size=12)
    text(s, 6.85, 5.15, 6.2, 2.3, [
        ("CPU", {"bold": True, "color": NAVY}),
        ("Broadcaster ISR: build the next subevent packet (Control Header, HEC-C, "
         "CRC-32) within the subevent gap, not within T_IFS.", {"space": 3}),
        ("Receiver ISR: parse and CRC-32 before the next subevent Rx; gap >= "
         "T_MSS (150 us) as on legacy BIS.", {"space": 2}),
        ("ULL: ISO-AL fragmentation / recombination and HCI between BIG events, "
         "same as legacy PHYs.", {"space": 2, "color": DGREY}),
    ], size=12)


def slide_hal(prs):
    s = new_slide(prs, "LE HDT packet coding behind the radio HAL")
    box(s, 0.5, 1.15, 5.8, 0.45, "Link Layer (PHY agnostic)", fill=GREEN, size=15,
        bold=True)
    text(s, 0.6, 1.7, 5.7, 3.0, [
        ("lll_conn.c, lll_central_iso.c, lll_peripheral_iso.c, lll_adv_iso.c, "
         "lll_sync_iso.c", {}),
        ("lll_hdt.c: SN / NESN, acks, payload windows, PF1 unit selection", {"space": 4}),
        ("Pass struct radio_hdt_hdr + payload pointers; read struct radio_hdt_pl, "
         "radio_hdt_rx_result", {"space": 4}),
    ], size=13)
    box(s, 6.95, 1.15, 5.9, 0.45, "Radio HAL (hal/radio_hdt.h)", fill=LBLUE, size=15,
        bold=True)
    text(s, 7.05, 1.7, 5.8, 3.0, [
        ("radio_hdt_rates_get(), radio_hdt_phy_get(ri), radio_hdt_time_get(octets, ri)",
         {}),
        ("radio_hdt_pkt_configure(pdu_type, phy), radio_hdt_ri_get(phy)", {"space": 4}),
        ("radio_hdt_tx_pkt_set(hpa, crc_init, hdr, payloads)", {"space": 4}),
        ("radio_hdt_rx_pkt_set(), radio_hdt_rx_pkt_parse(), "
         "radio_hdt_rx_payload_copy()", {"space": 4}),
        ("nRF: radio_hdt.c builds Control Header, Header / Payload Zone, HEC-C, "
         "HEC-P, CRC-32 in software on the 2M / 4M GFSK radio", {"space": 4}),
    ], size=13)
    line(s, 6.3, 2.4, 6.95, 2.4, head=True)
    box(s, 0.5, 4.4, 12.35, 0.45, "Radio mode and air time from the Rate Indicator",
        fill=GREEN, size=15, bold=True)
    text(s, 0.6, 4.95, 12.2, 2.4, [
        ("The Link Layer stores only the RI: ACL hdt.ri, CIS hdt.ri (Tx) and hdt.ri_rx; "
         "the BIG uses HDT4 when radio_hdt_rates_get() has it, else HDT2", {}),
        ("radio_hdt_phy_get(ri) returns the radio PHY, latched per ACL event and passed "
         "to radio_phy_set() and the delay functions (nRF: HDT2 on 2M, HDT3+ on 4M)",
         {"space": 4}),
        ("radio_hdt_rates_get() gives the rates offered in LLCP; radio_hdt_time_get() "
         "the air time for the HDT Data Length. Remaining in pdu.h: PHY_GFSK / PHY_LL "
         "for the generic PDU_*_US macros.", {"space": 4, "color": DGREY}),
    ], size=13)


def slide_status(prs):
    s = new_slide(prs, "Status and remaining milestones")
    done = [
        "M1  Kconfig and protocol definitions",
        "M2  HCI and Host support (BT_GAP_LE_PHY_HDT)",
        "M3  LLCP PHY Update with HDT Packet Address (HPA)",
        "M4  LLL emulation on nRF LE 2M (short format, PF0)",
        "M5  Throughput bsim on HDT: 644160 bps (nRF54L 4M: 1073600)",
        "M6  CIS on HDT: LL_CIS_REQ / IND [v2], CIS LLL",
        "M7c ISO Max_PDU cap 242 on HDT",
        "M8a Feature Page Exchange, peer HDT bit check",
        "M8b HCI HDT Default Parameters, LL_HDT_CONFIG_REQ / RSP",
        "M8c LL_LENGTH_REQ / RSP [v2], HCI Data Length [v2]",
        "Opt HCI Data Length [v2] Read / Default, Read All Features",
        "Rebased on github_bt_ctlr_next (FSU, subrating, SCI, 4M)",
        "M9a PF0 Extended Header, Rx Portion, ACL STOP / GO, NPI",
        "M9b HDT3..HDT7.5 rate selection, 4M radio mode for HDT3+",
        "Fix Peripheral lock step, PHY latched per connection event",
        "M9d ACL PF1, payload windows 2..4 (feature bit 82)",
        "M9e CIS PF1, payload windows 2..4 in LL_CIS_REQ [v2]",
        "All bsim targets: nRF52, nRF5340 app/net, nRF54L15 (no S1)",
        "BIG on HDT2 / HDT4, bap_broadcast samples",
        "Radio HAL: HDT packet coding, RI to radio mode and air time",
        "CIS on HDT: channel identifier from the HPA, as BIS",
        "BIG on LE 2M sent on Nordic 4M when HDT is off (HCI reports 2M)",
    ]
    tests = ["throughput_hdt, throughput_hdt_pf1",
             "cis.hdt, cis.hdt_pf1, cis.hdt_pf1_mixed_sdu",
             "bap_broadcast_sink: broadcast_audio_hdt.sh",
             "bap_broadcast_sink.phy_4m: broadcast_audio_phy_4m.sh"]
    nxt = [
        "M7  nrf54l15dk build, tIFS CPU measurement",
        "M9c Link Quality Feedback, LL_HDT_LQF_REPORTING_IND (bit 83)",
        "M10 Encryption Key Schedule, encrypted ACL / CIS on HDT",
        "M11 HDT test mode, CIG Parameters [v2], CIS Established [v3]",
    ]
    box(s, 0.5, 1.2, 6.0, 0.5, "Done (bsim)", fill=GREEN, size=18, bold=True)
    box(s, 6.85, 1.2, 6.0, 0.5, "Remaining", fill=ORANGE, size=18, bold=True)
    text(s, 0.6, 1.8, 6.2, 5.6, [(d, {"space": 1}) for d in done]
         + [("        " + d, {"space": 1, "size": 11, "color": DGREY}) for d in tests],
         size=12)
    text(s, 6.95, 1.9, 5.8, 5.0, [(d, {"space": 10}) for d in nxt], size=15)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "hdt_overview.pptx")
    prs = Presentation()
    prs.slide_width = Inches(13.333)
    prs.slide_height = Inches(7.5)
    slide_title(prs)
    slide_msc(prs)
    slide_cis_msc(prs)
    slide_packet(prs)
    slide_formats(prs)
    slide_phys(prs)
    slide_timeline(prs)
    slide_cpu(prs)
    slide_pf1_acl_timing(prs)
    slide_pf1_cig_timing(prs)
    slide_pf1_extra_payloads(prs)
    slide_pf1_acl_msc(prs)
    slide_pf1_cig_msc(prs)
    slide_big_msc(prs)
    slide_big_packet(prs)
    slide_big_timing(prs)
    slide_hal(prs)
    slide_status(prs)
    prs.save(out)
    print(out)


if __name__ == "__main__":
    main()
