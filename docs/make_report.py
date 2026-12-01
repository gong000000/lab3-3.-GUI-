#!/usr/bin/env python3
"""
REPORT.md를 전문 보고서 형식의 DOCX로 만들고 PDF로 변환한다.

- 표지, 목차(페이지 번호 포함), 머리글/바닥글, 그림/표 캡션
- 1~9번 실행 화면 전체 수록
- LibreOffice headless로 PDF 변환

사용법:
    python docs/make_report.py

필요 패키지:
    pip install python-docx pymupdf pillow
"""
from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import pymupdf as fitz  # PyMuPDF
from PIL import Image
from docx import Document
from docx.enum.table import WD_ALIGN_VERTICAL, WD_TABLE_ALIGNMENT
from docx.enum.text import (
    WD_ALIGN_PARAGRAPH,
    WD_LINE_SPACING,
    WD_TAB_ALIGNMENT,
    WD_TAB_LEADER,
)
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

DOCS = Path(__file__).resolve().parent
SOURCE = DOCS / "REPORT.md"
DOCX_PATH = DOCS / "REPORT.docx"
PDF_PATH = DOCS / "REPORT.pdf"

BODY_FONT = "맑은 고딕"
CODE_FONT = "Consolas"
ACCENT = RGBColor(0x1F, 0x38, 0x64)
ACCENT2 = RGBColor(0x2E, 0x53, 0x95)
MUTED = RGBColor(0x55, 0x5F, 0x6D)
GRID = "B8C4D9"

CONTENT_WIDTH_CM = 16.6


# ---------------------------------------------------------------------------
# Markdown parser (REPORT.md의 부분집합)
# ---------------------------------------------------------------------------
def norm(text: str) -> str:
    return re.sub(r"\s+", " ", text).strip()


def strip_markup(text: str) -> str:
    text = re.sub(r"\*\*(.+?)\*\*", r"\1", text)
    text = re.sub(r"`([^`]+)`", r"\1", text)
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    return text


def parse_metadata(lines: list[str]) -> dict[str, str]:
    metadata: dict[str, str] = {}
    for line in lines:
        if not line.strip().startswith("|"):
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) != 2:
            continue
        key, value = cells
        if set(key) <= {"-", ":", " "} or set(value) <= {"-", ":", " "}:
            continue
        metadata[key] = value
    return metadata


def is_table_separator(cells: list[str]) -> bool:
    return bool(cells) and all(re.fullmatch(r":?-{3,}:?", c.strip()) for c in cells)


def parse_blocks(lines: list[str]) -> list[tuple]:
    blocks: list[tuple] = []
    i = 0
    n = len(lines)

    while i < n:
        line = lines[i]
        stripped = line.strip()

        if not stripped or stripped == "---":
            i += 1
            continue

        # heading
        m = re.match(r"^(#{2,4})\s+(.*)$", stripped)
        if m:
            level = len(m.group(1)) - 1
            blocks.append(("heading", level, m.group(2).strip()))
            i += 1
            continue

        # fenced code
        if stripped.startswith("```"):
            i += 1
            code_lines: list[str] = []
            while i < n and not lines[i].strip().startswith("```"):
                code_lines.append(lines[i])
                i += 1
            i += 1
            blocks.append(("code", "\n".join(code_lines)))
            continue

        # image
        m = re.match(r"^!\[(.*?)\]\((.*?)\)\s*$", stripped)
        if m:
            blocks.append(("image", m.group(1).strip(), m.group(2).strip()))
            i += 1
            continue

        # table
        if stripped.startswith("|"):
            rows: list[list[str]] = []
            while i < n and lines[i].strip().startswith("|"):
                cells = [c.strip() for c in lines[i].strip().strip("|").split("|")]
                if not is_table_separator(cells):
                    rows.append(cells)
                i += 1
            if rows:
                blocks.append(("table", rows))
            continue

        # bullet list
        if re.match(r"^-\s+", stripped):
            items: list[str] = []
            current = re.sub(r"^-\s+", "", stripped)
            i += 1
            while i < n:
                nxt = lines[i]
                if not nxt.strip():
                    i += 1
                    break
                if re.match(r"^-\s+", nxt.strip()):
                    items.append(current)
                    current = re.sub(r"^-\s+", "", nxt.strip())
                    i += 1
                    continue
                if nxt.startswith("  ") and not nxt.strip().startswith(("|", "```", "#")):
                    current += " " + nxt.strip()
                    i += 1
                    continue
                break
            items.append(current)
            blocks.append(("bullets", items))
            continue

        # numbered list
        if re.match(r"^\d+\.\s+", stripped):
            items = []
            current = re.sub(r"^\d+\.\s+", "", stripped)
            i += 1
            while i < n:
                nxt = lines[i]
                if not nxt.strip():
                    i += 1
                    break
                if re.match(r"^\d+\.\s+", nxt.strip()):
                    items.append(current)
                    current = re.sub(r"^\d+\.\s+", "", nxt.strip())
                    i += 1
                    continue
                if nxt.startswith("  ") and not nxt.strip().startswith(("|", "```", "#")):
                    current += " " + nxt.strip()
                    i += 1
                    continue
                break
            items.append(current)
            blocks.append(("numbers", items))
            continue

        # paragraph
        paragraph_lines = [stripped]
        i += 1
        while i < n:
            nxt = lines[i]
            ns = nxt.strip()
            if not ns or ns == "---":
                break
            if re.match(r"^(#{2,4})\s+", ns):
                break
            if ns.startswith(("```", "|", "![")):
                break
            if re.match(r"^-\s+", ns) or re.match(r"^\d+\.\s+", ns):
                break
            paragraph_lines.append(ns)
            i += 1
        blocks.append(("paragraph", " ".join(paragraph_lines)))

    return blocks


def load_report() -> tuple[str, dict[str, str], list[tuple]]:
    lines = SOURCE.read_text(encoding="utf-8").splitlines()
    title = "실습 3. 쓰레드, 소켓 및 GUI 프로그래밍"
    for line in lines:
        if line.startswith("# "):
            title = line[2:].strip()
            break

    # 표지 메타데이터 표: 첫 번째 | ... | 블록
    meta_start = None
    for idx, line in enumerate(lines):
        if line.strip().startswith("|"):
            meta_start = idx
            break
    metadata: dict[str, str] = {}
    body_start = 0
    if meta_start is not None:
        meta_lines = []
        idx = meta_start
        while idx < len(lines) and lines[idx].strip().startswith("|"):
            meta_lines.append(lines[idx])
            idx += 1
        metadata = parse_metadata(meta_lines)
        body_start = idx

    while body_start < len(lines) and lines[body_start].strip() in ("", "---"):
        body_start += 1

    blocks = parse_blocks(lines[body_start:])
    return title, metadata, blocks


# ---------------------------------------------------------------------------
# DOCX helpers
# ---------------------------------------------------------------------------
def set_run_font(run, size=10.5, bold=None, color=None, name=BODY_FONT, italic=None):
    run.font.name = name
    run.font.size = Pt(size)
    if bold is not None:
        run.bold = bold
    if italic is not None:
        run.italic = italic
    if color is not None:
        run.font.color.rgb = color
    rpr = run._element.get_or_add_rPr()
    rfonts = rpr.get_or_add_rFonts()
    rfonts.set(qn("w:ascii"), name)
    rfonts.set(qn("w:hAnsi"), name)
    rfonts.set(qn("w:eastAsia"), BODY_FONT if name != CODE_FONT else BODY_FONT)


def set_style_font(style, size=10.5, bold=None, color=None, name=BODY_FONT):
    style.font.name = name
    style.font.size = Pt(size)
    if bold is not None:
        style.font.bold = bold
    if color is not None:
        style.font.color.rgb = color
    rpr = style.element.get_or_add_rPr()
    rfonts = rpr.get_or_add_rFonts()
    rfonts.set(qn("w:ascii"), name)
    rfonts.set(qn("w:hAnsi"), name)
    rfonts.set(qn("w:eastAsia"), BODY_FONT)


def add_bottom_border(paragraph, color="B8C4D9", size="6", space="2"):
    ppr = paragraph._p.get_or_add_pPr()
    pbdr = OxmlElement("w:pBdr")
    bottom = OxmlElement("w:bottom")
    bottom.set(qn("w:val"), "single")
    bottom.set(qn("w:sz"), size)
    bottom.set(qn("w:space"), space)
    bottom.set(qn("w:color"), color)
    pbdr.append(bottom)
    ppr.append(pbdr)


def shade_paragraph(paragraph, fill="F5F7FA"):
    ppr = paragraph._p.get_or_add_pPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), fill)
    ppr.append(shd)


def add_paragraph_border(paragraph, color="D8DEE9", size="4"):
    ppr = paragraph._p.get_or_add_pPr()
    pbdr = OxmlElement("w:pBdr")
    for edge in ("top", "left", "bottom", "right"):
        el = OxmlElement(f"w:{edge}")
        el.set(qn("w:val"), "single")
        el.set(qn("w:sz"), size)
        el.set(qn("w:space"), "4")
        el.set(qn("w:color"), color)
        pbdr.append(el)
    ppr.append(pbdr)


def shade_cell(cell, fill):
    tcpr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), fill)
    tcpr.append(shd)


def set_cell_margins(cell, top=50, left=80, bottom=50, right=80):
    tcpr = cell._tc.get_or_add_tcPr()
    tcmar = OxmlElement("w:tcMar")
    for side, value in (("top", top), ("left", left), ("bottom", bottom), ("right", right)):
        el = OxmlElement(f"w:{side}")
        el.set(qn("w:w"), str(value))
        el.set(qn("w:type"), "dxa")
        tcmar.append(el)
    tcpr.append(tcmar)


def set_table_borders(table, color=GRID):
    tblpr = table._tbl.tblPr
    borders = OxmlElement("w:tblBorders")
    for edge in ("top", "left", "bottom", "right", "insideH", "insideV"):
        el = OxmlElement(f"w:{edge}")
        el.set(qn("w:val"), "single")
        el.set(qn("w:sz"), "4")
        el.set(qn("w:space"), "0")
        el.set(qn("w:color"), color)
        borders.append(el)
    tblpr.append(borders)


def mark_header_row(row):
    trpr = row._tr.get_or_add_trPr()
    header = OxmlElement("w:tblHeader")
    header.set(qn("w:val"), "true")
    trpr.append(header)


def mark_row_no_split(row):
    trpr = row._tr.get_or_add_trPr()
    trpr.append(OxmlElement("w:cantSplit"))


def add_page_number(paragraph):
    paragraph.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = paragraph.add_run("– ")
    set_run_font(run, size=8.5, color=MUTED)

    fld_run = paragraph.add_run()
    set_run_font(fld_run, size=8.5, color=MUTED)
    begin = OxmlElement("w:fldChar")
    begin.set(qn("w:fldCharType"), "begin")
    instr = OxmlElement("w:instrText")
    instr.set(qn("xml:space"), "preserve")
    instr.text = " PAGE "
    sep = OxmlElement("w:fldChar")
    sep.set(qn("w:fldCharType"), "separate")
    text = OxmlElement("w:t")
    text.text = "1"
    end = OxmlElement("w:fldChar")
    end.set(qn("w:fldCharType"), "end")
    fld_run._r.append(begin)
    fld_run._r.append(instr)
    fld_run._r.append(sep)
    fld_run._r.append(text)
    fld_run._r.append(end)

    run = paragraph.add_run(" –")
    set_run_font(run, size=8.5, color=MUTED)


def add_header(section, title, author):
    header = section.header
    p = header.paragraphs[0]
    p.text = ""
    p.paragraph_format.tab_stops.add_tab_stop(
        Cm(CONTENT_WIDTH_CM), WD_TAB_ALIGNMENT.RIGHT
    )
    left = p.add_run(title)
    set_run_font(left, size=8.5, color=MUTED)
    right = p.add_run("\t" + author)
    set_run_font(right, size=8.5, color=MUTED)
    add_bottom_border(p, color="D8DEE9", size="4", space="2")


def add_inline(paragraph, text, size=10.5, color=None, base_bold=False):
    pattern = re.compile(r"(\*\*.+?\*\*|`[^`]+`|\[[^\]]+\]\([^)]+\))")
    pos = 0
    for match in pattern.finditer(text):
        if match.start() > pos:
            run = paragraph.add_run(text[pos:match.start()])
            set_run_font(run, size=size, bold=base_bold, color=color)
        token = match.group(0)
        if token.startswith("**"):
            run = paragraph.add_run(token[2:-2])
            set_run_font(run, size=size, bold=True, color=color)
        elif token.startswith("`"):
            run = paragraph.add_run(token[1:-1])
            set_run_font(run, size=size - 0.7, color=RGBColor(0x1F, 0x4E, 0x79), name=CODE_FONT)
        else:
            m = re.match(r"\[([^\]]+)\]\(([^)]+)\)", token)
            label = m.group(1) if m else token
            run = paragraph.add_run(label)
            set_run_font(run, size=size, bold=base_bold, color=RGBColor(0x1F, 0x4E, 0x79))
            run.font.underline = True
        pos = match.end()
    if pos < len(text):
        run = paragraph.add_run(text[pos:])
        set_run_font(run, size=size, bold=base_bold, color=color)


def add_body_paragraph(doc, text):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    p.paragraph_format.line_spacing = 1.55
    p.paragraph_format.space_after = Pt(6)
    p.paragraph_format.space_before = Pt(0)
    add_inline(p, text, size=10.5)
    return p


def add_list(doc, items, ordered=False):
    for index, item in enumerate(items, start=1):
        p = doc.add_paragraph()
        p.alignment = WD_ALIGN_PARAGRAPH.LEFT
        p.paragraph_format.line_spacing = 1.45
        p.paragraph_format.space_after = Pt(3)
        if ordered:
            p.paragraph_format.left_indent = Cm(0.75)
            p.paragraph_format.first_line_indent = Cm(-0.55)
            marker = p.add_run(f"{index}. ")
            set_run_font(marker, size=10.3)
        else:
            p.paragraph_format.left_indent = Cm(0.75)
            p.paragraph_format.first_line_indent = Cm(-0.4)
            marker = p.add_run("• ")
            set_run_font(marker, size=10.3)
        add_inline(p, item, size=10.3)


def add_caption(doc, text, kind="table"):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.LEFT
    p.paragraph_format.space_before = Pt(8 if kind == "table" else 4)
    p.paragraph_format.space_after = Pt(3 if kind == "table" else 10)
    p.paragraph_format.keep_with_next = kind == "table"
    m = re.match(r"(그림\s*\d+\.|표\s*\d+\.)\s*(.*)", text)
    if m:
        r1 = p.add_run(m.group(1) + " ")
        set_run_font(r1, size=9, bold=True, color=ACCENT)
        r2 = p.add_run(m.group(2))
        set_run_font(r2, size=9, color=MUTED)
    else:
        r = p.add_run(text)
        set_run_font(r, size=9, color=MUTED)
    return p


def add_code_block(doc, code):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.LEFT
    p.paragraph_format.left_indent = Cm(0.3)
    p.paragraph_format.right_indent = Cm(0.3)
    p.paragraph_format.space_before = Pt(4)
    p.paragraph_format.space_after = Pt(8)
    p.paragraph_format.line_spacing = 1.0
    p.paragraph_format.keep_together = True
    shade_paragraph(p, "F4F7FB")
    add_paragraph_border(p, "D8DEE9", "4")
    lines = code.split("\n")
    for idx, line in enumerate(lines):
        run = p.add_run(line)
        set_run_font(run, size=8.6, color=RGBColor(0x1F, 0x29, 0x37), name=CODE_FONT)
        for text_element in run._element.iter(qn("w:t")):
            text_element.set(qn("xml:space"), "preserve")
        if idx != len(lines) - 1:
            run.add_break()
    return p


def add_table(doc, rows):
    if not rows:
        return
    cols = max(len(r) for r in rows)
    table = doc.add_table(rows=len(rows), cols=cols)
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = True
    table.style = "Table Grid"
    set_table_borders(table)

    if cols == 2:
        widths = [4.2, 12.4]
    elif cols == 3:
        widths = [4.4, 4.8, 7.4]
    elif cols == 4:
        widths = [3.2, 4.8, 3.8, 4.8]
    else:
        widths = [CONTENT_WIDTH_CM / cols] * cols

    for r_idx, row in enumerate(rows):
        cells = table.rows[r_idx].cells
        for c_idx in range(cols):
            cell = cells[c_idx]
            cell.width = Cm(widths[c_idx] if c_idx < len(widths) else CONTENT_WIDTH_CM / cols)
            cell.vertical_alignment = WD_ALIGN_VERTICAL.CENTER
            set_cell_margins(cell)
            p = cell.paragraphs[0]
            p.paragraph_format.space_before = Pt(0)
            p.paragraph_format.space_after = Pt(0)
            p.paragraph_format.line_spacing = 1.15
            p.alignment = WD_ALIGN_PARAGRAPH.LEFT
            value = row[c_idx] if c_idx < len(row) else ""
            add_inline(p, value, size=9, base_bold=(r_idx == 0))
            if r_idx == 0:
                shade_cell(cell, "DCE6F2")
            elif r_idx % 2 == 0:
                shade_cell(cell, "F7F9FC")
        mark_row_no_split(table.rows[r_idx])
    mark_header_row(table.rows[0])

    spacer = doc.add_paragraph()
    spacer.paragraph_format.space_after = Pt(2)
    spacer.paragraph_format.line_spacing = 0.6


def add_figure(doc, caption, image_path):
    path = (DOCS / image_path).resolve()
    if not path.exists():
        print(f"[WARN] 이미지 없음: {path}")
        add_body_paragraph(doc, f"[이미지 누락: {caption}]")
        return

    with Image.open(path) as img:
        px_w, px_h = img.size
    aspect = px_h / px_w if px_w else 0

    if caption.startswith("그림 8.") or "07_http_web" in image_path:
        max_w, max_h = 15.8, 12.4
    elif caption.startswith("그림 10."):
        max_w, max_h = 13.5, 12.0
    elif caption.startswith("그림 9."):
        max_w, max_h = 11.5, 12.0
    elif caption.startswith("그림 5.") or caption.startswith("그림 6."):
        max_w, max_h = 16.2, 20.0
    elif caption.startswith("그림 6-"):
        max_w, max_h = 16.2, 20.0
    elif caption.startswith("그림 1."):
        max_w, max_h = 15.2, 11.8
    else:
        max_w, max_h = 16.2, 10.6

    width = min(max_w, max_h / aspect if aspect else max_w)
    doc.add_picture(str(path), width=Cm(width))
    p = doc.paragraphs[-1]
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(8)
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.keep_with_next = True

    cap = add_caption(doc, caption, kind="figure")
    cap.alignment = WD_ALIGN_PARAGRAPH.CENTER


def setup_document(doc, header_author=""):
    section = doc.sections[0]
    section.page_width = Cm(21.0)
    section.page_height = Cm(29.7)
    section.left_margin = Cm(2.2)
    section.right_margin = Cm(2.2)
    section.top_margin = Cm(2.5)
    section.bottom_margin = Cm(2.2)
    section.header_distance = Cm(1.0)
    section.footer_distance = Cm(1.0)
    section.different_first_page_header_footer = True

    normal = doc.styles["Normal"]
    set_style_font(normal, size=10.5)
    normal.paragraph_format.line_spacing = 1.55
    normal.paragraph_format.space_after = Pt(6)
    normal.paragraph_format.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY

    h1 = doc.styles["Heading 1"]
    set_style_font(h1, size=16, bold=True, color=ACCENT)
    h1.paragraph_format.space_before = Pt(18)
    h1.paragraph_format.space_after = Pt(8)
    h1.paragraph_format.keep_with_next = True

    h2 = doc.styles["Heading 2"]
    set_style_font(h2, size=12.5, bold=True, color=ACCENT2)
    h2.paragraph_format.space_before = Pt(13)
    h2.paragraph_format.space_after = Pt(5)
    h2.paragraph_format.keep_with_next = True

    h3 = doc.styles["Heading 3"]
    set_style_font(h3, size=11, bold=True, color=ACCENT2)
    h3.paragraph_format.space_before = Pt(10)
    h3.paragraph_format.space_after = Pt(4)
    h3.paragraph_format.keep_with_next = True

    for style_name in ("List Bullet", "List Number"):
        style = doc.styles[style_name]
        set_style_font(style, size=10.3)

    add_header(section, "Lab 3. 쓰레드, 소켓 및 GUI 프로그래밍", header_author)
    add_page_number(section.footer.paragraphs[0])

    # Word가 문서를 열 때 PAGE 필드를 갱신하도록 설정
    settings = doc.settings.element
    update = OxmlElement("w:updateFields")
    update.set(qn("w:val"), "true")
    settings.append(update)

    doc.core_properties.title = "실습 3. 쓰레드, 소켓 및 GUI 프로그래밍 결과 보고서"
    doc.core_properties.author = "류동엽"
    doc.core_properties.subject = "시스템 프로그래밍 Lab 3"
    doc.core_properties.keywords = "pthread, socket, epoll, HTTP, CGI, GTK"


def add_cover(doc, title, metadata):
    for _ in range(3):
        p = doc.add_paragraph()
        p.paragraph_format.space_after = Pt(0)

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = p.add_run("시스템 프로그래밍 실습 보고서")
    set_run_font(run, size=12, bold=False, color=MUTED)

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(28)
    p.paragraph_format.space_after = Pt(2)
    run = p.add_run("Lab 3")
    set_run_font(run, size=18, bold=True, color=ACCENT2)

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(2)
    p.paragraph_format.space_after = Pt(8)
    run = p.add_run("쓰레드, 소켓 및 GUI 프로그래밍")
    set_run_font(run, size=24, bold=True, color=ACCENT)

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_after = Pt(18)
    run = p.add_run("결과 보고서")
    set_run_font(run, size=15, bold=False, color=MUTED)

    line = doc.add_paragraph()
    line.paragraph_format.space_before = Pt(6)
    line.paragraph_format.space_after = Pt(26)
    add_bottom_border(line, color="1F3864", size="12", space="1")

    values = [
        ("이름", metadata.get("이름", "류동엽")),
        ("학번", metadata.get("학번", "20223154")),
        ("전공", metadata.get("전공", "컴퓨터소프트웨어공학과")),
        ("과목", metadata.get("과목", "시스템 프로그래밍")),
        ("제출일", metadata.get("제출일", "2026. 12. 01.")),
    ]

    table = doc.add_table(rows=len(values), cols=2)
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = False
    tblpr = table._tbl.tblPr
    borders = OxmlElement("w:tblBorders")
    for edge in ("top", "left", "bottom", "right", "insideH", "insideV"):
        el = OxmlElement(f"w:{edge}")
        el.set(qn("w:val"), "none")
        borders.append(el)
    tblpr.append(borders)

    for idx, (key, value) in enumerate(values):
        row = table.rows[idx]
        row.cells[0].width = Cm(3.2)
        row.cells[1].width = Cm(7.4)
        for cell in row.cells:
            set_cell_margins(cell, top=60, bottom=60, left=40, right=40)
        p0 = row.cells[0].paragraphs[0]
        p0.alignment = WD_ALIGN_PARAGRAPH.RIGHT
        r0 = p0.add_run(key + " :")
        set_run_font(r0, size=10.5, bold=True, color=ACCENT)
        p1 = row.cells[1].paragraphs[0]
        p1.alignment = WD_ALIGN_PARAGRAPH.LEFT
        r1 = p1.add_run(value)
        set_run_font(r1, size=10.5, color=RGBColor(0x22, 0x22, 0x22))

    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(26)
    repo = metadata.get("저장소", "https://github.com/gong000000/lab3-3.-GUI-.git")
    run = p.add_run(repo)
    set_run_font(run, size=8.5, color=MUTED)
    run.font.underline = True

    doc.add_page_break()


def add_toc(doc, headings, page_map):
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(8)
    run = p.add_run("목차")
    set_run_font(run, size=20, bold=True, color=ACCENT)
    add_bottom_border(p, color="1F3864", size="10", space="2")

    for level, title in headings:
        if level > 2:
            continue
        text = strip_markup(title)
        page = page_map.get(norm(text), "00")
        p = doc.add_paragraph()
        p.paragraph_format.space_before = Pt(2 if level == 1 else 0)
        p.paragraph_format.space_after = Pt(0)
        p.paragraph_format.line_spacing = 0.95
        if level == 2:
            p.paragraph_format.left_indent = Cm(0.7)
        p.paragraph_format.tab_stops.add_tab_stop(
            Cm(CONTENT_WIDTH_CM), WD_TAB_ALIGNMENT.RIGHT, WD_TAB_LEADER.DOTS
        )
        r1 = p.add_run(text)
        set_run_font(r1, size=10.2 if level == 1 else 9.4,
                     bold=(level == 1), color=RGBColor(0x22, 0x22, 0x22))
        r2 = p.add_run("\t" + str(page))
        set_run_font(r2, size=9.2, bold=False, color=MUTED)

    doc.add_page_break()


def add_heading_block(doc, level, text):
    if level == 1 and text.startswith("부록"):
        doc.add_page_break()
    p = doc.add_paragraph(style=f"Heading {level}")
    p.paragraph_format.keep_with_next = True
    add_inline(p, text, size={1: 16, 2: 12.5, 3: 11}[level],
               color=ACCENT if level == 1 else ACCENT2, base_bold=True)
    if level == 1:
        add_bottom_border(p, color="B8C4D9", size="6", space="3")
    return p


def build_docx(title, metadata, blocks, page_map):
    doc = Document()
    author = f"{metadata.get('이름', '류동엽')} ({metadata.get('학번', '20223154')})"
    setup_document(doc, author)
    add_cover(doc, title, metadata)

    headings = [(level, text) for kind, level, text in
                [b for b in blocks if b[0] == "heading"]
                if level <= 2]
    add_toc(doc, headings, page_map)

    for block in blocks:
        kind = block[0]
        if kind == "heading":
            _, level, text = block
            add_heading_block(doc, level, text)
        elif kind == "paragraph":
            text = block[1]
            if re.match(r"^\*\*표\s*\d+\.", text):
                add_caption(doc, text.strip("*").strip(), kind="table")
            else:
                add_body_paragraph(doc, text)
        elif kind == "bullets":
            add_list(doc, block[1], ordered=False)
        elif kind == "numbers":
            add_list(doc, block[1], ordered=True)
        elif kind == "table":
            add_table(doc, block[1])
        elif kind == "code":
            add_code_block(doc, block[1])
        elif kind == "image":
            _, caption, path = block
            add_figure(doc, caption, path)

    doc.save(DOCX_PATH)
    return headings


# ---------------------------------------------------------------------------
# PDF 변환 및 목차 페이지 번호
# ---------------------------------------------------------------------------
def find_soffice() -> str | None:
    candidates = [
        r"C:\Program Files\LibreOffice\program\soffice.exe",
        r"C:\Program Files (x86)\LibreOffice\program\soffice.exe",
    ]
    for candidate in candidates:
        if Path(candidate).exists():
            return candidate
    return shutil.which("soffice") or shutil.which("libreoffice")


def convert_pdf():
    soffice = find_soffice()
    if soffice is None:
        print("LibreOffice를 찾지 못했습니다.")
        return False
    if PDF_PATH.exists():
        PDF_PATH.unlink()

    profile = Path(tempfile.mkdtemp(prefix="lo-report-"))
    profile_uri = profile.as_uri()

    cmd = [
        soffice,
        "--headless",
        "--norestore",
        f"-env:UserInstallation={profile_uri}",
        "--convert-to",
        "pdf:writer_pdf_Export",
        "--outdir",
        str(DOCS),
        str(DOCX_PATH),
    ]
    result = subprocess.run(cmd, capture_output=True, text=True,
                            encoding="utf-8", errors="replace")
    if result.returncode != 0:
        print(result.stdout)
        print(result.stderr)
        return False

    for _ in range(30):
        if PDF_PATH.exists() and PDF_PATH.stat().st_size > 0:
            return True
        time.sleep(0.2)
    return False


def extract_pages(headings) -> dict[str, int]:
    doc = fitz.open(PDF_PATH)
    mapping: dict[str, int] = {}
    for item in doc.get_toc():
        level, text, page = item
        if level <= 2:
            mapping.setdefault(norm(text), int(page))
    doc.close()

    # 누락된 제목은 PDF 텍스트에서 보조 검색 (목차 페이지는 건너뛴다)
    missing = [norm(strip_markup(t)) for _, t in headings
               if norm(strip_markup(t)) not in mapping]
    if missing:
        doc = fitz.open(PDF_PATH)
        start = min(3, len(doc))
        for title in missing:
            for index in range(start, len(doc)):
                text = norm(doc[index].get_text("text"))
                if title and title in text:
                    mapping[title] = index + 1
                    break
        doc.close()
    return mapping


def main():
    title, metadata, blocks = load_report()
    headings = [(block[1], block[2]) for block in blocks if block[0] == "heading"]

    page_map: dict[str, int] = {}
    for attempt in range(4):
        build_docx(title, metadata, blocks, page_map)
        if not convert_pdf():
            sys.exit(1)
        new_map = extract_pages(headings)
        print(f"[pass {attempt + 1}] toc entries={len(new_map)} pages={fitz.open(PDF_PATH).page_count}")
        if new_map == page_map:
            break
        page_map = new_map

    # 실제 PDF 쪽수와 목차 페이지 번호 일치 여부 확인
    doc = fitz.open(PDF_PATH)
    print(f"생성 완료: {PDF_PATH} ({doc.page_count} pages)")
    print(f"DOCX: {DOCX_PATH}")
    doc.close()


if __name__ == "__main__":
    main()
