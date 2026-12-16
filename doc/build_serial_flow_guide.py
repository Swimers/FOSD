from pathlib import Path

from docx import Document
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.shared import Inches, Pt, RGBColor
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parent
ASSETS = ROOT / "serial-flow-assets"
OUTPUT = ROOT / "串口连接、波长查看与数据保存操作流程.docx"


def prep_images():
    raw_log = ASSETS / "02-serial-log-raw.png"
    log_out = ASSETS / "02-serial-log.jpg"
    if raw_log.exists():
        with Image.open(raw_log) as source:
            # Show received text at a useful size without enlarging unrelated UI.
            image = source.crop((424, 145, 808, 376)).convert("RGB")
            image = image.resize((1152, 753), Image.Resampling.LANCZOS)
            draw = ImageDraw.Draw(image)
            draw.rounded_rectangle((18, 18, 1134, 735), radius=14, outline=(23, 133, 187), width=7)
            draw.ellipse((32, 26, 100, 94), fill=(12, 125, 184), outline="white", width=4)
            font = ImageFont.truetype(r"C:\Windows\Fonts\arial.ttf", 42)
            draw.text((66, 60), "1", font=font, fill="white", anchor="mm")
            image.save(log_out, quality=92)

    raw_table = ASSETS / "03-wavelength-table-raw.png"
    table_out = ASSETS / "03-wavelength-table.jpg"
    if raw_table.exists():
        with Image.open(raw_table) as source:
            image = source.crop((430, 85, 803, 286)).convert("RGB")
        draw = ImageDraw.Draw(image)
        font = ImageFont.truetype(r"C:\Windows\Fonts\arial.ttf", 18)
        for x, y, number in ((150, 24, 1), (285, 95, 2)):
            radius = 13
            draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=(12, 125, 184), outline="white", width=2)
            draw.text((x, y), str(number), font=font, fill="white", anchor="mm")
        image.save(table_out, quality=95)

    curve_full = ASSETS / "04-wavelength-curve-full.jpg"
    if curve_full.exists():
        curve_path = ASSETS / "04-wavelength-curve.jpg"
        with Image.open(curve_full) as source:
            # Keep the plot and channel filters in frame; omit unrelated panels.
            image = source.crop((465, 0, 2040, 1280))
            image.save(curve_path, quality=95)

    save_path = ASSETS / "05-save-controls.jpg"
    if curve_full.exists():
        # Crop the data-save controls only. Exclude the separate curve-image
        # button so the screenshot stays within the requested data workflow.
        with Image.open(curve_full) as source:
            image = source.crop((2040, 470, 2310, 708)).convert("RGB")
        draw = ImageDraw.Draw(image)
        font = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 12)
        # Show only the requested original-wavelength data type as selected.
        for box in ((141, 84, 157, 99), (32, 112, 48, 127), (141, 112, 157, 127)):
            draw.rounded_rectangle(box, radius=2, fill=(249, 250, 252), outline=(125, 143, 163), width=1)
        draw.rectangle((34, 170, 190, 195), fill=(255, 255, 255))
        draw.text((39, 175), "选择保存目录", font=font, fill=(73, 82, 93))

        marker_font = ImageFont.truetype(r"C:\Windows\Fonts\arial.ttf", 17)

        def marker(x, y, number):
            radius = 13
            draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=(12, 125, 184), outline="white", width=2)
            draw.text((x, y), str(number), font=marker_font, fill="white", anchor="mm")

        marker(249, 56, 1)   # File format
        marker(126, 92, 2)   # Data-type checkboxes
        marker(252, 183, 3)  # Save location
        marker(252, 222, 4)  # Start saving
        image.save(save_path, quality=94)


def set_cell_shading(cell, fill):
    tc_pr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:fill"), fill)
    tc_pr.append(shd)


def add_page_field(paragraph):
    run = paragraph.add_run()
    begin = OxmlElement("w:fldChar")
    begin.set(qn("w:fldCharType"), "begin")
    instruction = OxmlElement("w:instrText")
    instruction.set(qn("xml:space"), "preserve")
    instruction.text = " PAGE "
    separate = OxmlElement("w:fldChar")
    separate.set(qn("w:fldCharType"), "separate")
    result = OxmlElement("w:t")
    result.text = "1"
    end = OxmlElement("w:fldChar")
    end.set(qn("w:fldCharType"), "end")
    for item in (begin, instruction, separate, result, end):
        run._r.append(item)


def set_run_font(run, *, size=None, bold=None, color=None):
    run.font.name = "Microsoft YaHei"
    run._element.rPr.rFonts.set(qn("w:eastAsia"), "Microsoft YaHei")
    if size is not None:
        run.font.size = Pt(size)
    if bold is not None:
        run.bold = bold
    if color is not None:
        run.font.color.rgb = RGBColor(*color)


def add_para(doc, text, *, style=None, after=5, before=0, line=1.08, bold_lead=None):
    p = doc.add_paragraph(style=style)
    p.paragraph_format.space_before = Pt(before)
    p.paragraph_format.space_after = Pt(after)
    p.paragraph_format.line_spacing = line
    if bold_lead and text.startswith(bold_lead):
        set_run_font(p.add_run(bold_lead), bold=True, size=10.5, color=(35, 65, 87))
        set_run_font(p.add_run(text[len(bold_lead):]), size=10.5)
    else:
        set_run_font(p.add_run(text), size=10.5)
    return p


def add_heading(doc, text, level=1):
    p = doc.add_paragraph(style=f"Heading {level}")
    p.paragraph_format.keep_with_next = True
    p.paragraph_format.space_before = Pt(9 if level == 1 else 5)
    p.paragraph_format.space_after = Pt(4)
    run = p.add_run(text)
    set_run_font(run, size=14 if level == 1 else 11.5, bold=True,
                 color=(23, 83, 117) if level == 1 else (35, 65, 87))
    return p


def add_figure(doc, filename, width, caption):
    p = doc.add_paragraph()
    p.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p.paragraph_format.space_before = Pt(1)
    p.paragraph_format.space_after = Pt(1)
    p.paragraph_format.keep_together = True
    p.paragraph_format.keep_with_next = True
    p.add_run().add_picture(str(ASSETS / filename), width=Inches(width))
    c = doc.add_paragraph()
    c.alignment = WD_ALIGN_PARAGRAPH.CENTER
    c.paragraph_format.space_after = Pt(5)
    c.paragraph_format.keep_together = True
    set_run_font(c.add_run(caption), size=8.5, color=(94, 104, 112))


def build_document():
    doc = Document()
    section = doc.sections[0]
    section.page_width = Inches(8.27)
    section.page_height = Inches(11.69)
    section.top_margin = Inches(0.68)
    section.bottom_margin = Inches(0.62)
    section.left_margin = Inches(0.72)
    section.right_margin = Inches(0.72)

    normal = doc.styles["Normal"]
    normal.font.name = "Microsoft YaHei"
    normal._element.rPr.rFonts.set(qn("w:eastAsia"), "Microsoft YaHei")
    normal.font.size = Pt(10.5)
    normal.paragraph_format.space_after = Pt(5)
    normal.paragraph_format.line_spacing = 1.08
    for name in ("Heading 1", "Heading 2"):
        style = doc.styles[name]
        style.font.name = "Microsoft YaHei"
        style._element.rPr.rFonts.set(qn("w:eastAsia"), "Microsoft YaHei")

    title = doc.add_paragraph()
    title.alignment = WD_ALIGN_PARAGRAPH.CENTER
    title.paragraph_format.space_after = Pt(2)
    set_run_font(title.add_run("串口连接、波长查看与数据保存"), size=20, bold=True, color=(23, 83, 117))
    subtitle = doc.add_paragraph()
    subtitle.alignment = WD_ALIGN_PARAGRAPH.CENTER
    subtitle.paragraph_format.space_after = Pt(10)
    set_run_font(subtitle.add_run("解调仪上位机操作流程"), size=12, color=(94, 104, 112))

    add_para(doc, "按本流程完成串口连接后，可在上位机中确认解调仪发送的波长数据与曲线，并将原始波长保存为 CSV 或 SQLite 文件。", after=6)
    note = doc.add_table(rows=1, cols=1)
    note.autofit = True
    set_cell_shading(note.cell(0, 0), "EAF3F7")
    p = note.cell(0, 0).paragraphs[0]
    p.paragraph_format.space_after = Pt(2)
    p.paragraph_format.space_before = Pt(2)
    set_run_font(p.add_run("操作范围："), size=9.5, bold=True, color=(23, 83, 117))
    set_run_font(p.add_run("仅包括串口连接、波长数据与曲线查看、原始波长保存。下方界面数据用于流程演示，真实设备读数以实际采集结果为准。"), size=9.5)

    add_heading(doc, "1. 连接解调仪串口", 1)
    add_para(doc, "点击串口设置区的“刷新”，从串口列表中选择与解调仪相连的 COM 端口。若使用真实设备，选择设备管理器中对应的端口；串口已被其他程序占用时，先关闭占用程序。", bold_lead="点击串口设置区的“刷新”，")
    add_para(doc, "根据解调仪配置填写波特率、数据位、校验位、停止位和流控，然后点击“打开”。连接成功后按钮显示“关闭”。图中示例参数为 115200、8 数据位、无校验、1 停止位、无流控；实际参数以设备配置为准。", after=3)
    add_figure(doc, "01-serial-connect.jpg", 2.4, "图 1　①选择串口；②将解调数据源切换为串口；③打开/关闭串口。示例为虚拟串口接收端。")

    add_heading(doc, "2. 将解调数据源切换为串口", 1)
    add_para(doc, "确认串口处于打开状态后，在“解调数据源”开关上选择“串口”。只有数据源切到串口，波长表和曲线才会使用串口收到的数据。")
    add_para(doc, '下位机按行发送文本，例如 printf("CH%d_S%d=%f\\n", n, i, opt_fiber_t->cur_wl[n][i]);。上位机按换行解析，每条记录包含通道编号、传感器编号和波长值。', after=1)

    doc.add_page_break()
    add_heading(doc, "3. 检查串口接收日志", 1)
    add_para(doc, "打开“串口”页，将接收显示设为“字符串（UTF-8）”。有数据到达时，日志会显示接收时间、串口端点和波长记录摘要；连续出现接收记录表示串口链路正在收数。", after=2)
    add_figure(doc, "02-serial-log.jpg", 6.1, "图 2　①接收日志窗口；确认出现报文行和接收摘要。截图为模拟报文示例。")
    add_para(doc, "若日志没有新记录，先核对 COM 端口和串口参数，再确认“解调数据源”已切换为“串口”。如需查看原始字节，可勾选“显示原始 Hex”；日常确认文本报文时保留 UTF-8 显示即可。", after=5)

    add_heading(doc, "4. 查看波长数据表", 1)
    add_para(doc, "打开“波长”页，查看表格中的通道、传感器和波长（nm）。收到新的完整波长记录后，表格数值会更新。协议中的通道和传感器编号从 0 开始，表格按从 1 开始的编号显示；例如报文 CH0_S0 对应表格中的通道 1、传感器 1。", after=2)
    add_figure(doc, "03-wavelength-table.jpg", 3.8, "图 3　①表格字段；②当前波长读数。")

    doc.add_page_break()
    add_heading(doc, "5. 查看波长曲线", 1)
    add_para(doc, "打开“波长曲线”页。横轴为时间，纵轴为波长（nm）；图例按通道与传感器标识曲线。曲线随串口数据持续刷新，可用下方通道复选框选择要显示的通道，再点击“应用筛选”。", after=2)
    add_figure(doc, "04-wavelength-curve.jpg", 6.55, "图 4　①波长曲线页；②时间-波长曲线区；③通道筛选；④曲线图例。曲线为界面演示数据。")
    add_para(doc, "确认曲线有连续的新采样点后，进入右侧“保存与输出”面板设置数据文件。若曲线为空，先回到串口日志和波长表，确认收到数据且数据源仍为串口。", after=4)

    doc.add_page_break()
    add_heading(doc, "6. 保存原始波长数据", 1)
    add_para(doc, "在“保存与输出”面板选择“原始波长”，其他数据类型不勾选。然后按以下顺序设置文件格式、保存位置并开始记录。", after=3)
    add_figure(doc, "05-save-controls.jpg", 2.65, "图 5　①文件格式；②仅勾选原始波长；③保存目录；④开始保存。")

    steps = [
        ("选择格式。", "在“格式”中选择 CSV（.csv）或 SQLite（.sqlite）。"),
        ("指定位置。", "勾选“自动命名（含时间戳）”时，点击“浏览”选择保存目录；取消自动命名时，点击“浏览”选择完整文件路径，并确认扩展名与格式一致。"),
        ("开始保存。", "点击“开始保存”。按钮变为“停止保存”后表示正在记录；保持串口连接和数据输入，直到本次采集结束。"),
        ("结束并核对。", "点击“停止保存”结束记录。确认目标目录中生成文件，并检查文件内有时间、通道、传感器与波长记录。")
    ]
    for lead, body in steps:
        add_para(doc, lead + body, bold_lead=lead, after=3)
    add_para(doc, "保存期间格式、数据类型和路径设置会锁定。需要修改时，先停止保存，再调整设置后重新开始。", after=1)

    footer = section.footer.paragraphs[0]
    footer.alignment = WD_ALIGN_PARAGRAPH.CENTER
    footer.paragraph_format.space_before = Pt(3)
    set_run_font(footer.add_run("串口连接、波长查看与数据保存操作流程　　"), size=8, color=(120, 130, 138))
    add_page_field(footer)

    doc.core_properties.title = "串口连接、波长查看与数据保存操作流程"
    doc.core_properties.subject = "解调仪上位机串口数据采集与保存"
    doc.core_properties.author = "FOSD"
    doc.save(OUTPUT)
    return OUTPUT


if __name__ == "__main__":
    prep_images()
    print(build_document())
