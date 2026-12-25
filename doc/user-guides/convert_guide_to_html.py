"""Convert doc/user-guides/解调仪上位机使用指南-V1.0.docx to QTextBrowser-friendly HTML."""
from __future__ import annotations

import html
import re
import zipfile
from pathlib import Path
import xml.etree.ElementTree as ET

NS = {
    "w": "http://schemas.openxmlformats.org/wordprocessingml/2006/main",
    "r": "http://schemas.openxmlformats.org/officeDocument/2006/relationships",
    "a": "http://schemas.openxmlformats.org/drawingml/2006/main",
    "pic": "http://schemas.openxmlformats.org/drawingml/2006/picture",
    "wp": "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing",
    "rel": "http://schemas.openxmlformats.org/package/2006/relationships",
}

W = f"{{{NS['w']}}}"
R = f"{{{NS['r']}}}"
A = f"{{{NS['a']}}}"


def load_relationships(zf: zipfile.ZipFile) -> dict[str, str]:
    rels: dict[str, str] = {}
    if "word/_rels/document.xml.rels" not in zf.namelist():
        return rels
    root = ET.fromstring(zf.read("word/_rels/document.xml.rels"))
    for rel in root:
        rid = rel.attrib.get("Id")
        target = rel.attrib.get("Target", "")
        if rid and target:
            rels[rid] = target
    return rels


def load_heading_styles(zf: zipfile.ZipFile) -> dict[str, int]:
    """Map Word styleId -> heading level (1..4) using styles.xml."""
    levels: dict[str, int] = {}
    if "word/styles.xml" not in zf.namelist():
        return levels
    root = ET.fromstring(zf.read("word/styles.xml"))
    for style in root.findall(f"{W}style"):
        sid = style.attrib.get(f"{W}styleId", "")
        name_el = style.find(f"{W}name")
        name = name_el.attrib.get(f"{W}val", "") if name_el is not None else ""
        outline = style.find(f"{W}pPr/{W}outlineLvl")
        if outline is not None:
            val = outline.attrib.get(f"{W}val")
            if val and val.isdigit():
                lvl = int(val) + 1
                if 1 <= lvl <= 6:
                    levels[sid] = lvl
                    continue
        m = re.match(r"^(?:heading|标题)\s*(\d+)$", name, re.IGNORECASE)
        if m:
            levels[sid] = min(6, int(m.group(1)))
        elif name.lower() == "title":
            levels[sid] = 1
    return levels


def render_run_text(run: ET.Element, rels: dict[str, str], media_map: dict[str, str]) -> str:
    parts: list[str] = []
    rpr = run.find(f"{W}rPr")
    bold = False
    italic = False
    underline = False
    if rpr is not None:
        b = rpr.find(f"{W}b")
        if b is not None and b.attrib.get(f"{W}val", "true").lower() not in ("false", "0"):
            bold = True
        it = rpr.find(f"{W}i")
        if it is not None and it.attrib.get(f"{W}val", "true").lower() not in ("false", "0"):
            italic = True
        u = rpr.find(f"{W}u")
        if u is not None and u.attrib.get(f"{W}val", "single").lower() != "none":
            underline = True

    text_buf: list[str] = []
    for child in run:
        tag = child.tag
        if tag == f"{W}t":
            text_buf.append(child.text or "")
        elif tag == f"{W}tab":
            text_buf.append("    ")
        elif tag in (f"{W}br", f"{W}cr"):
            if text_buf:
                parts.append(wrap_style(html.escape("".join(text_buf)), bold, italic, underline))
                text_buf.clear()
            parts.append("<br/>")
        elif tag == f"{W}drawing":
            if text_buf:
                parts.append(wrap_style(html.escape("".join(text_buf)), bold, italic, underline))
                text_buf.clear()
            for blip in child.findall(f".//{A}blip"):
                rid = blip.attrib.get(f"{R}embed", "")
                target = rels.get(rid, "")
                if target in media_map:
                    src = html.escape(media_map[target])
                    parts.append(
                        f'<p class="img-wrap"><img src="{src}" width="760" alt="{src}"/></p>'
                    )
    if text_buf:
        parts.append(wrap_style(html.escape("".join(text_buf)), bold, italic, underline))
    return "".join(parts)


def wrap_style(text: str, bold: bool, italic: bool, underline: bool) -> str:
    if not text:
        return ""
    if bold:
        text = f"<b>{text}</b>"
    if italic:
        text = f"<i>{text}</i>"
    if underline:
        text = f"<u>{text}</u>"
    return text


def paragraph_plain_text(p: ET.Element) -> str:
    return "".join(t.text or "" for t in p.findall(f".//{W}t")).strip()


def convert_docx(docx_path: Path, html_path: Path, media_dir_name: str = "user-guide-media") -> None:
    media_dir = html_path.parent / media_dir_name
    media_dir.mkdir(parents=True, exist_ok=True)
    for old in media_dir.glob("*"):
        if old.is_file():
            old.unlink()

    with zipfile.ZipFile(docx_path, "r") as zf:
        rels = load_relationships(zf)
        heading_styles = load_heading_styles(zf)

        media_map: dict[str, str] = {}
        for entry in sorted(zf.namelist()):
            if entry.startswith("word/media/"):
                name = Path(entry).name
                (media_dir / name).write_bytes(zf.read(entry))
                rel_target = entry[len("word/"):]  # media/image1.jpg
                media_map[rel_target] = f"{media_dir_name}/{name}"

        doc_root = ET.fromstring(zf.read("word/document.xml"))
        body = doc_root.find(f"{W}body")
        if body is None:
            raise RuntimeError("Missing w:body in document.xml")

        body_html: list[str] = []
        toc_entries: list[tuple[int, str, str]] = []
        list_open = False
        section_idx = 0

        def close_list() -> None:
            nonlocal list_open
            if list_open:
                body_html.append("</ul>")
                list_open = False

        for elem in body:
            if elem.tag == f"{W}p":
                ppr = elem.find(f"{W}pPr")
                style_id = ""
                is_list = False
                if ppr is not None:
                    pstyle = ppr.find(f"{W}pStyle")
                    if pstyle is not None:
                        style_id = pstyle.attrib.get(f"{W}val", "")
                    if ppr.find(f"{W}numPr") is not None:
                        is_list = True

                content_parts: list[str] = []
                for child in elem:
                    if child.tag == f"{W}r":
                        content_parts.append(render_run_text(child, rels, media_map))
                    elif child.tag == f"{W}hyperlink":
                        for sub in child.findall(f"{W}r"):
                            content_parts.append(render_run_text(sub, rels, media_map))
                content = "".join(content_parts).strip()
                plain = paragraph_plain_text(elem)

                if not content:
                    close_list()
                    continue

                if content.startswith('<p class="img-wrap">') and not plain:
                    close_list()
                    body_html.append(content)
                    continue

                level = heading_styles.get(style_id, 0)
                if level == 0 and re.match(r"^(?:第\s*[一二三四五六七八九十\d]+\s*章|\d+\.\s+\S)", plain):
                    if len(plain) <= 60:
                        level = 2
                elif level == 0 and re.match(r"^\d+\.\d+\s+\S", plain):
                    if len(plain) <= 60:
                        level = 3

                if level > 0 and plain:
                    close_list()
                    section_idx += 1
                    anchor = f"sec-{section_idx}"
                    tag = f"h{min(level, 4)}"
                    body_html.append(f'<{tag} id="{anchor}">{html.escape(plain)}</{tag}>')
                    if level <= 3:
                        toc_entries.append((level, anchor, plain))
                elif is_list:
                    if not list_open:
                        body_html.append("<ul>")
                        list_open = True
                    body_html.append(f"<li>{content}</li>")
                else:
                    close_list()
                    # Split out any inline image blocks cleanly
                    if '<p class="img-wrap">' in content:
                        body_html.append(content)
                    else:
                        body_html.append(f"<p>{content}</p>")

            elif elem.tag == f"{W}tbl":
                close_list()
                body_html.append('<table>')
                for r_idx, row in enumerate(elem.findall(f"{W}tr")):
                    body_html.append("<tr>")
                    cell_tag = "th" if r_idx == 0 else "td"
                    for cell in row.findall(f"{W}tc"):
                        cell_lines: list[str] = []
                        for p in cell.findall(f"{W}p"):
                            line = "".join(
                                render_run_text(r, rels, media_map) for r in p.findall(f"{W}r")
                            ).strip()
                            if line:
                                cell_lines.append(line)
                        body_html.append(f"<{cell_tag}>{'<br/>'.join(cell_lines)}</{cell_tag}>")
                    body_html.append("</tr>")
                body_html.append("</table>")

        close_list()

    toc_html = ""
    if toc_entries:
        toc_items = []
        for level, anchor, title in toc_entries:
            cls = "toc-sub" if level >= 3 else "toc-main"
            toc_items.append(f'<li class="{cls}"><a href="#{anchor}">{html.escape(title)}</a></li>')
        toc_html = (
            '<div class="toc"><p class="toc-title"><b>目录</b></p><ul>'
            + "".join(toc_items)
            + "</ul></div>"
        )

    full_html = f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8"/>
<title>解调仪上位机使用指南 V1.0</title>
<style>
  body {{
    font-family: "Microsoft YaHei", "Segoe UI", sans-serif;
    font-size: 10pt;
    line-height: 1.65;
    margin: 18px 22px;
  }}
  h1 {{ font-size: 17pt; margin-top: 8px; margin-bottom: 10px; }}
  h2 {{ font-size: 13.5pt; margin-top: 20px; margin-bottom: 8px; border-bottom: 1px solid #888; padding-bottom: 4px; }}
  h3 {{ font-size: 11.5pt; margin-top: 14px; margin-bottom: 6px; }}
  h4 {{ font-size: 10.5pt; margin-top: 10px; margin-bottom: 4px; }}
  p {{ margin: 6px 0; }}
  ul {{ margin: 6px 0 8px 20px; padding: 0; }}
  li {{ margin: 3px 0; }}
  table {{ border-collapse: collapse; width: 100%; margin: 10px 0; }}
  th, td {{ border: 1px solid #888; padding: 6px 10px; text-align: left; vertical-align: top; }}
  th {{ font-weight: bold; }}
  .toc {{ margin: 10px 0 18px 0; padding: 10px 14px; border: 1px solid #888; }}
  .toc-title {{ margin: 0 0 6px 0; font-size: 11pt; }}
  .toc ul {{ margin: 0 0 0 18px; }}
  .toc-sub {{ margin-left: 16px; }}
  .img-wrap {{ text-align: center; margin: 12px 0; }}
  a {{ text-decoration: none; }}
</style>
</head>
<body>
{toc_html}
{"".join(body_html)}
</body>
</html>
"""
    html_path.write_text(full_html, encoding="utf-8")
    print(f"Converted {docx_path.name} -> {html_path} ({len(media_map)} images, {len(toc_entries)} TOC items)")


if __name__ == "__main__":
    base = Path(__file__).resolve().parent
    convert_docx(
        base / "解调仪上位机使用指南-V1.0.docx",
        base / "解调仪上位机使用指南-V1.0.html",
    )
