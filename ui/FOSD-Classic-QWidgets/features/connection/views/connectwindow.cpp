#include "FOSD-Classic-QWidgets/features/connection/views/connectwindow.h"
#include "FOSD-Classic-QWidgets/common/FormBinding.h"
#include "FOSD-Classic-QWidgets/common/UiResources.h"
#include "ui_connectwindow.h"
#include "FOSD-Classic-QWidgets/features/connection/views/ConnectionRenderers.h"
#include <QLineEdit>
#include <QPushButton>
#include <QCheckBox>
#include <QSpinBox>
#include <QMouseEvent>
#include <QTextBlock>
#include <QTextCursor>
#include "FOSD-Classic-QWidgets/controls/qcustomplot/qcustomplot.h"
namespace fosd {
namespace ui {
namespace classic {
ConnectionView::ConnectionView(QWidget *parent) : QWidget(parent), m_ui(new Ui::connectwindow) {
    initializeFosdUiResources();
    m_ui->setupUi(this);
    m_ui->ptedit_UdpRec->setMaximumBlockCount(200);
    m_ui->ptedit_UdpRec->setUndoRedoEnabled(false);
    m_ui->ptedit_UdpRec->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_ui->cbox_UdpDisplayMode->setToolTip(tr("有效包显示接收时间、协议、序号和记录数；此选项仅切换未识别包的预览格式"));
    initializeSpectrum();

    m_binding = new FormBinding(PanelId::Connection, this, this);
    for (auto *edit : findChildren<QLineEdit *>()) {
        if (edit->objectName().startsWith("edit_SerialCommand") ||
            edit->objectName() == "edit_SavePath") {
            connect(edit, &QLineEdit::editingFinished, this, [this, edit]() {
                emit m_binding->actionTriggered(PanelId::Connection, edit->objectName());
            });
        }
    }
    for (auto *spin : {m_ui->spin_SerialMaxLines, m_ui->spin_UdpMaxLines, m_ui->spin_TcpMaxLines}) {
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, spin](int) {
            emit m_binding->actionTriggered(PanelId::Connection, spin->objectName());
        });
    }
}

ConnectionView::~ConnectionView() = default;

ViewEvents *ConnectionView::events() const {
    return m_binding;
}

QVariantMap ConnectionView::values() const {
    return m_binding->values();
}

void ConnectionView::applyFields(const QVariantMap &fields) {
    auto ordinary=fields;
    if(fields.contains("cplot_Spectrum")){
        renderSpectrum(m_ui->cplot_Spectrum,fields.value("cplot_Spectrum").toMap(),this);
        ordinary.remove("cplot_Spectrum");
    }
    
    for(auto *log:{m_ui->ptedit_SerialRec,m_ui->ptedit_UdpRec,m_ui->ptedit_TcpRec}){
        const auto value = fields.value(log->objectName());
        if(value.typeId() == QMetaType::QVariantMap&&value.toMap().contains("entries")){
            appendTrafficEntries(log,value.toMap());
            ordinary.remove(log->objectName());
        }
    }
    m_binding->applyFields(ordinary);

    if (fields.contains("_spectrumReset"))
        resetSpectrumView();

    if (fields.contains("cplot_Spectrum"))
        refreshSpectrumSelection();
        
    if (fields.contains("edit_SavePath"))
        m_ui->edit_SavePath->setToolTip(m_ui->edit_SavePath->text());
    if (fields.contains("_recordingFilePath")) {
        const auto path = fields.value("_recordingFilePath").toString();
        m_ui->label_RecordingFileSize->setToolTip(path.isEmpty() ? tr("实际输出文件的当前大小") : path);
    }
    if (fields.contains("_recordingRuntimeError")) {
        const auto error = fields.value("_recordingRuntimeError").toString();
        m_ui->label_RecordingRuntimeState->setToolTip(error.isEmpty() ? tr("当前数据记录状态") : error);
    }

    m_ui->pbtn_SaveDynamic->setText(m_ui->pbtn_SaveDynamic->isChecked() ? tr("停止保存") : tr("开始保存"));
}

void ConnectionView::initializeSpectrum() {
    auto *plot = m_ui->cplot_Spectrum;
    plot->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom | QCP::iSelectPlottables);
    plot->axisRect()->setRangeDrag(Qt::Horizontal | Qt::Vertical);
    plot->axisRect()->setRangeZoom(Qt::Horizontal | Qt::Vertical);
    plot->setProperty("spectrumAutoRange", true);
    plot->xAxis->setLabel(tr("时间 (s)"));
    plot->yAxis->setLabel(tr("波长 (nm)"));
    plot->setSelectionTolerance(10);
    // Place legend below the curve area in a multi-column grid so 20+ sensors do not overflow vertically.
    plot->plotLayout()->addElement(1, 0, plot->legend);
    plot->plotLayout()->setRowStretchFactor(0, 1.0);
    plot->plotLayout()->setRowStretchFactor(1, 0.001);
    plot->legend->setFillOrder(QCPLayoutGrid::foColumnsFirst, false);
    plot->legend->setWrap(8);
    plot->legend->setColumnSpacing(10);
    plot->legend->setRowSpacing(2);
    plot->legend->setIconSize(14, 8);
    plot->legend->setIconTextPadding(4);
    plot->legend->setMargins(QMargins(4, 3, 4, 3));
    QFont legendFont = plot->legend->font();
    legendFont.setPointSize(8);
    plot->legend->setFont(legendFont);
    connect(m_ui->ckbox_SpectrumAutoRange, &QCheckBox::toggled, this, [this, plot](bool enabled) {
        plot->setProperty("spectrumAutoRange", enabled);
        if (enabled) {
            plot->rescaleAxes();
            plot->replot(QCustomPlot::rpQueuedReplot);
        }
    });
    connect(plot, &QCustomPlot::mousePress, this, [this](QMouseEvent *event) {
        if (event->button() == Qt::LeftButton)
            m_ui->ckbox_SpectrumAutoRange->setChecked(false);
    });
    connect(plot, &QCustomPlot::mouseWheel, this, [this](QWheelEvent *) {
        m_ui->ckbox_SpectrumAutoRange->setChecked(false);
    });
    connect(plot, &QCustomPlot::mouseDoubleClick, this, [this](QMouseEvent *) { resetSpectrumView(); });
    connect(plot, &QCustomPlot::plottableClick, this,
        [this](QCPAbstractPlottable *plottable, int index, QMouseEvent *) {
            auto *graph = qobject_cast<QCPGraph *>(plottable);
            if (!graph || index < 0 || index >= graph->dataCount())
                return;
            m_selectedCurve = graph->name();
            m_selectedTime = graph->data()->at(index)->key;
            m_hasSpectrumSelection = true;
            refreshSpectrumSelection();
        });
    setSpectrumTheme(false);
}

void ConnectionView::resetSpectrumView() {
    m_ui->ckbox_SpectrumAutoRange->setChecked(true);
    m_ui->cplot_Spectrum->rescaleAxes();
    m_ui->cplot_Spectrum->replot(QCustomPlot::rpQueuedReplot);
}

void ConnectionView::refreshSpectrumSelection() {
    if (!m_hasSpectrumSelection)
        return;
    auto *plot = m_ui->cplot_Spectrum;
    bool found = false;
    for (int i = 0; i < plot->graphCount(); ++i) {
        auto *graph = plot->graph(i);
        graph->setSelection(QCPDataSelection());
        if (graph->name() != m_selectedCurve)
            continue;
        const auto point = graph->data()->findBegin(m_selectedTime, false);
        if (point == graph->data()->constEnd() || !qFuzzyCompare(point->key + 1.0, m_selectedTime + 1.0))
            continue;
        const int index = int(point - graph->data()->constBegin());
        graph->setSelection(QCPDataSelection(QCPDataRange(index, index + 1)));
        m_ui->lab_SpectrumPointValue->setText(tr("%1  |  时间 %2 s  |  波长 %3 nm")
            .arg(m_selectedCurve).arg(point->key, 0, 'f', 3).arg(point->value, 0, 'f', 6));
        found = true;
    }
    if (!found) {
        m_hasSpectrumSelection = false;
        m_ui->lab_SpectrumPointValue->setText(tr("所选数据点已移出显示窗口"));
    }
    plot->replot(QCustomPlot::rpQueuedReplot);
}

void ConnectionView::setSpectrumTheme(bool dark) {
    for (auto *log : {m_ui->ptedit_SerialRec, m_ui->ptedit_UdpRec, m_ui->ptedit_TcpRec}) {
        log->setProperty("trafficDarkTheme", dark);
        for (auto block = log->document()->begin(); block.isValid(); block = block.next()) {
            if (block.userState() != 1 && block.userState() != 2)
                continue;
            const bool outgoing = block.userState() == 2;
            const QString blockText = block.text();
            const int sep = blockText.indexOf(QChar(0x2028));
            const int blockStart = block.position();
            const QColor metaColor(outgoing ? (dark ? "#7aa2cf" : "#4b6b94")
                                            : (dark ? "#849cb5" : "#5c6f84"));
            const QColor dataColor(outgoing ? (dark ? "#73b7ff" : "#1d4ed8")
                                            : (dark ? "#63df91" : "#15803d"));
            QTextCursor cursor(block);
            if (sep >= 0) {
                cursor.setPosition(blockStart);
                cursor.setPosition(blockStart + sep + 1, QTextCursor::KeepAnchor);
                QTextCharFormat metaFormat;
                metaFormat.setForeground(metaColor);
                cursor.mergeCharFormat(metaFormat);
                cursor.setPosition(blockStart + sep + 1);
                cursor.setPosition(blockStart + blockText.size(), QTextCursor::KeepAnchor);
                QTextCharFormat dataFormat;
                dataFormat.setForeground(dataColor);
                cursor.mergeCharFormat(dataFormat);
            } else {
                cursor.select(QTextCursor::BlockUnderCursor);
                QTextCharFormat format;
                format.setForeground(dataColor);
                cursor.mergeCharFormat(format);
            }
        }
    }
    auto *plot = m_ui->cplot_Spectrum;
    plot->setProperty("spectrumDarkTheme", dark);
    const QColor background = dark ? QColor("#182231") : QColor("#ffffff");
    const QColor foreground = dark ? QColor("#b1bfd2") : QColor("#52647d");
    const QColor grid = dark ? QColor("#33445b") : QColor("#e2e8f0");
    plot->setBackground(QBrush(background));
    plot->axisRect()->setBackground(QBrush(background));
    for (auto *axis : {plot->xAxis, plot->yAxis, plot->xAxis2, plot->yAxis2}) {
        axis->setBasePen(QPen(foreground));
        axis->setTickPen(QPen(foreground));
        axis->setSubTickPen(QPen(foreground));
        axis->setTickLabelColor(foreground);
        axis->setLabelColor(foreground);
        axis->grid()->setPen(QPen(grid, 1, Qt::DotLine));
        axis->grid()->setSubGridPen(QPen(grid.darker(110), 1, Qt::DotLine));
        axis->grid()->setZeroLinePen(QPen(grid));
    }
    plot->legend->setBrush(QBrush(background));
    plot->legend->setBorderPen(QPen(grid));
    plot->legend->setTextColor(foreground);
    for (int i = 0; i < plot->graphCount(); ++i)
        plot->graph(i)->setPen(QPen(QColor::fromHsv((i * 47) % 360, dark ? 160 : 210, dark ? 245 : 175), 1.6));
    plot->replot(QCustomPlot::rpQueuedReplot);
}

void ConnectionView::clearSensitiveFields() {
    m_binding->clearSensitiveFields();
}

void ConnectionView::showStatus(const QString &message) {
    m_binding->showStatus(message);
}

} // namespace classic
} // namespace ui
} // namespace fosd
