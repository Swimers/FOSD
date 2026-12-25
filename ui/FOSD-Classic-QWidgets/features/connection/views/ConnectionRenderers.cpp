#include "FOSD-Classic-QWidgets/features/connection/views/ConnectionRenderers.h"
#include "FOSD-Classic-QWidgets/controls/qcustomplot/qcustomplot.h"
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextCursor>
#include <QScrollBar>
#include <QToolTip>

namespace fosd {
namespace ui {
namespace classic {
void renderSpectrum(QCustomPlot *plot, const QVariantMap &data, QWidget *owner) {
    if (data.contains("savePath")) {
        const auto p = data["savePath"].toString();
        const bool ok =
            p.endsWith(".jpg", Qt::CaseInsensitive)
                ? plot->saveJpg(p)
                : p.endsWith(".bmp", Qt::CaseInsensitive) ? plot->saveBmp(p) : plot->savePng(p);
        QToolTip::showText(owner->mapToGlobal(QPoint(20, 20)),
                           ok ? QObject::tr("图片已保存") : QObject::tr("图片保存失败"), owner);
        return;
    }

    if (data.contains("series")) {
        const auto allSeries = data["series"].toList();
        const int availWidth = qMax(plot->axisRect()->width(), plot->width() - 60);
        const int legendCols = qBound(1, availWidth / 92, 16);
        const bool graphCountChanged = plot->graphCount() != allSeries.size();
        plot->legend->setWrap(legendCols);
        while (plot->graphCount() > allSeries.size())
            plot->removeGraph(plot->graphCount() - 1);
        int index = 0;
        for (const auto &v : allSeries) {
            const auto series = v.toMap();
            QVector<double> x, y;
            for (const auto &sample : series["samples"].toList()) {
                const auto p = sample.toList();
                if (p.size() == 2) {
                    x.append(p[0].toDouble());
                    y.append(p[1].toDouble());
                }
            }
            auto *g = index < plot->graphCount() ? plot->graph(index) : plot->addGraph();
            const bool dark = plot->property("spectrumDarkTheme").toBool();
            g->setName(series["name"].toString());
            g->setPen(
                QPen(QColor::fromHsv((index * 47) % 360, dark ? 160 : 210, dark ? 245 : 175), 1.6));
            g->setData(x, y);
            g->setSelectable(QCP::stSingleData);
            g->selectionDecorator()->setScatterStyle(
                QCPScatterStyle(QCPScatterStyle::ssCircle, QColor("#f39c12"), QColor("#f39c12"), 8),
                QCPScatterStyle::spAll);
            ++index;
        }
        plot->xAxis->setLabel(QObject::tr("时间 (s)"));
        plot->yAxis->setLabel(QObject::tr("波长 (nm)"));
        if (plot->legend->fillOrder() != QCPLayoutGrid::foColumnsFirst ||
            plot->property("spectrumLegendCols").toInt() != legendCols || graphCountChanged) {
            plot->legend->setFillOrder(QCPLayoutGrid::foColumnsFirst, true);
            plot->setProperty("spectrumLegendCols", legendCols);
        }
        plot->legend->setVisible(!allSeries.isEmpty());
        if (!plot->property("spectrumAutoRange").isValid() ||
            plot->property("spectrumAutoRange").toBool())
            plot->rescaleAxes();
        plot->replot(QCustomPlot::rpQueuedReplot);
        return;
    }
}
void appendTrafficEntries(QPlainTextEdit *edit, const QVariantMap &data) {
    if (data.contains("maxBlocks"))
        edit->setMaximumBlockCount(qMax(0, data.value("maxBlocks").toInt()));
    const bool follow = edit->verticalScrollBar()->value() == edit->verticalScrollBar()->maximum();
    if (data.value("clear").toBool())
        edit->clear();
    QTextCursor cursor(edit->document());
    cursor.movePosition(QTextCursor::End);
    const bool dark = edit->property("trafficDarkTheme").toBool();
    const double basePt = edit->font().pointSizeF() > 0 ? edit->font().pointSizeF() : 9.0;
    for (const auto &value : data.value("entries").toList()) {
        const auto row = value.toMap();
        const bool outgoing = row.value("outgoing").toBool();
        if (!edit->document()->isEmpty())
            cursor.insertBlock();
        QString header = row.value("header").toString();
        QString payload = row.value("data").toString();
        if (header.isEmpty() && payload.isEmpty()) {
            const QString raw = row.value("text").toString();
            const int sep = raw.indexOf('\n');
            if (sep >= 0) {
                header = raw.left(sep);
                payload = raw.mid(sep + 1);
            } else {
                header = raw;
            }
        }
        // Metadata line: smaller, normal weight, muted color.
        QTextCharFormat metaFormat;
        metaFormat.setFontPointSize(qMax(8.0, basePt - 0.5));
        metaFormat.setFontWeight(QFont::Normal);
        metaFormat.setForeground(
            QColor(outgoing ? (dark ? "#7aa2cf" : "#4b6b94") : (dark ? "#849cb5" : "#5c6f84")));
        // Data line(s): larger, bold, high-contrast TX/RX color.
        QTextCharFormat dataFormat;
        dataFormat.setFontPointSize(qMax(11.0, basePt + 2.0));
        dataFormat.setFontWeight(QFont::Bold);
        dataFormat.setForeground(
            QColor(outgoing ? (dark ? "#73b7ff" : "#1d4ed8") : (dark ? "#63df91" : "#15803d")));
        // A line separator keeps metadata and data lines in one block, so the
        // document limit and theme recoloring always operate on whole frames.
        cursor.insertText(header.replace('\n', QChar(0x2028)), metaFormat);
        if (!payload.isEmpty()) {
            cursor.insertText(QString(QChar(0x2028)), metaFormat);
            cursor.insertText(payload.replace('\n', QChar(0x2028)), dataFormat);
        }
        auto block = cursor.block();
        block.setUserState(outgoing ? 2 : 1);
    }
    if (follow)
        edit->verticalScrollBar()->setValue(edit->verticalScrollBar()->maximum());
}
} // namespace classic
} // namespace ui
} // namespace fosd
