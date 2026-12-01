#!/usr/bin/env python3
"""REPORT.md를 HTML로 변환한 뒤 Edge/Chrome headless로 PDF를 만든다.

사용법 (Windows):
    python docs/make_pdf.py

필요 패키지:
    pip install markdown
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

try:
    import markdown
except ImportError:
    sys.exit("markdown 패키지가 필요합니다: pip install markdown")


DOCS_DIR = Path(__file__).resolve().parent
SOURCE = DOCS_DIR / "REPORT.md"
HTML_OUTPUT = DOCS_DIR / "REPORT.html"
PDF_OUTPUT = DOCS_DIR / "REPORT.pdf"

CSS = """
@page {
    size: A4;
    margin: 17mm 15mm 17mm 15mm;
}
* { box-sizing: border-box; }
html { -webkit-print-color-adjust: exact; print-color-adjust: exact; }
body {
    margin: 0;
    color: #1f2937;
    font-family: "Malgun Gothic", "맑은 고딕", "NanumGothic", "Noto Sans KR", sans-serif;
    font-size: 10.3pt;
    line-height: 1.62;
}
h1 {
    margin: 0 0 14px;
    padding-bottom: 10px;
    border-bottom: 3px solid #2b4c7e;
    color: #2b4c7e;
    font-size: 20pt;
    line-height: 1.3;
    word-break: keep-all;
}
h2 {
    margin-top: 26px;
    padding-bottom: 5px;
    border-bottom: 1px solid #c9d4e5;
    color: #2b4c7e;
    font-size: 16pt;
    page-break-after: avoid;
}
h3 {
    margin-top: 18px;
    color: #33567f;
    font-size: 12.5pt;
    page-break-after: avoid;
}
h4 {
    margin-top: 14px;
    color: #33567f;
    font-size: 11pt;
    page-break-after: avoid;
}
p { margin: 7px 0; }
ul, ol { margin: 7px 0 7px 22px; padding: 0; }
li { margin: 3px 0; }
table {
    width: 100%;
    margin: 10px 0 14px;
    border-collapse: collapse;
    font-size: 9.4pt;
    page-break-inside: avoid;
}
th, td {
    border: 1px solid #c9d4e5;
    padding: 6px 8px;
    vertical-align: top;
    text-align: left;
}
th { background: #e8eefc; color: #243b5e; font-weight: 700; }
tr:nth-child(even) td { background: #fbfcff; }
code {
    padding: 1px 4px;
    border-radius: 3px;
    background: #eef2f8;
    color: #24476f;
    font-family: Consolas, "D2Coding", monospace;
    font-size: 9pt;
}
pre {
    margin: 9px 0 13px;
    padding: 9px 11px;
    border: 1px solid #d8e0eb;
    border-radius: 5px;
    background: #f6f8fb;
    font-family: Consolas, "D2Coding", monospace;
    font-size: 8.8pt;
    line-height: 1.45;
    white-space: pre-wrap;
    word-break: break-word;
    page-break-inside: avoid;
}
pre code { padding: 0; background: transparent; color: #1f2937; font-size: 8.8pt; }
img {
    display: block;
    max-width: 72%;
    margin: 10px auto 16px;
    border: 1px solid #c9d4e5;
    border-radius: 5px;
    page-break-inside: avoid;
}
figure {
    margin: 4px auto 6px;
    text-align: center;
    page-break-inside: avoid;
}
figure img {
    margin: 0 auto 6px;
    max-width: 40%;
}
figcaption {
    color: #5b6472;
    font-size: 9pt;
}
a { color: #2b4c7e; text-decoration: none; }
hr { margin: 20px 0; border: 0; border-top: 1px solid #d8e0eb; }
blockquote {
    margin: 10px 0;
    padding: 7px 12px;
    border-left: 4px solid #7f9cc4;
    background: #f4f7fc;
    color: #44546a;
}
"""


def render_html() -> None:
    text = SOURCE.read_text(encoding="utf-8")
    body = markdown.markdown(
        text,
        extensions=["tables", "fenced_code", "sane_lists", "toc"],
        output_format="html5",
    )
    html = f"""<!DOCTYPE html>
<html lang="ko">
<head>
<meta charset="utf-8">
<title>Lab 3 결과 보고서</title>
<style>{CSS}</style>
</head>
<body>
{body}
</body>
</html>
"""
    HTML_OUTPUT.write_text(html, encoding="utf-8")
    print(f"HTML 생성: {HTML_OUTPUT}")


def find_browser() -> str | None:
    candidates = [
        r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Google\Chrome\Application\chrome.exe",
        r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
    ]
    for candidate in candidates:
        if Path(candidate).exists():
            return candidate
    for name in ("msedge", "microsoft-edge", "google-chrome", "chromium", "chromium-browser"):
        found = shutil.which(name)
        if found:
            return found
    return None


def make_pdf() -> None:
    browser = find_browser()
    if browser is None:
        print("Edge/Chrome을 찾지 못했습니다. HTML만 생성했습니다.")
        return

    profile = tempfile.mkdtemp(prefix="lab3-report-")
    command = [
        browser,
        "--headless=new",
        "--disable-gpu",
        "--no-pdf-header-footer",
        f"--user-data-dir={profile}",
        f"--print-to-pdf={PDF_OUTPUT}",
        HTML_OUTPUT.as_uri(),
    ]
    try:
        subprocess.run(command, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except subprocess.CalledProcessError as error:
        print("PDF 생성 실패")
        print(error.stderr.decode("utf-8", errors="replace"))
        return
    finally:
        shutil.rmtree(profile, ignore_errors=True)

    if PDF_OUTPUT.exists():
        print(f"PDF 생성: {PDF_OUTPUT} ({PDF_OUTPUT.stat().st_size:,} bytes)")
    else:
        print("PDF 파일이 생성되지 않았습니다.")


if __name__ == "__main__":
    os.chdir(DOCS_DIR)
    render_html()
    make_pdf()
