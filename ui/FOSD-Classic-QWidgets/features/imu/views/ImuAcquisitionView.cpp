#include "ImuAcquisitionView.h"
#include "core/Datamodel/ImuFrame.h"
#include <QComboBox>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtMath>
#include <cmath>

namespace fosd {
namespace ui {
namespace classic {
namespace {
// ZYX yaw-pitch-roll decomposition of a normalized [w, x, y, z] quaternion.
std::array<double, 3> eulerDegrees(const std::array<double, 4> &q) {
    const double norm = std::sqrt(q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3]);
    const double w = q[0] / norm, x = q[1] / norm, y = q[2] / norm, z = q[3] / norm;
    const double sinPitch = qBound(-1.0, 2 * (w*y - z*x), 1.0);
    if (1.0 - std::abs(sinPitch) < 1e-12) {
        // At the singularity roll and yaw are coupled. Choose zero roll.
        const double yaw = std::remainder(qRadiansToDegrees(2 * std::atan2(z, w)), 360.0);
        return {{0, std::copysign(90.0, sinPitch), yaw}};
    }
    return {{qRadiansToDegrees(std::atan2(2 * (w*x + y*z), 1 - 2 * (x*x + y*y))),
             qRadiansToDegrees(std::asin(sinPitch)),
             qRadiansToDegrees(std::atan2(2 * (w*z + x*y), 1 - 2 * (y*y + z*z)))}};
}
}

ImuAcquisitionView::ImuAcquisitionView(QWidget *parent)
    : QWidget(parent), m_port(new QComboBox(this)), m_baud(new QComboBox(this)),
      m_refresh(new QPushButton(tr("刷新串口"), this)),
      m_start(new QPushButton(tr("开始采集"), this)),
      m_stop(new QPushButton(tr("停止采集"), this)), m_status(new QLabel(this)),
      m_recordingButton(new QPushButton(this)), m_recordingPath(new QLineEdit(this)),
      m_recordingStatus(new QLabel(this)),
      m_table(new QTableWidget(core::ImuCount, ColumnCount, this)) {
    setObjectName(QStringLiteral("page_ImuAcquisition"));
    setProperty("fosdPanelRoot", true);
    m_port->setObjectName(QStringLiteral("combo_ImuPort"));
    m_baud->setObjectName(QStringLiteral("combo_ImuBaud"));
    m_start->setObjectName(QStringLiteral("pbtn_ImuStart"));
    m_stop->setObjectName(QStringLiteral("pbtn_ImuStop"));
    m_recordingButton->setObjectName(QStringLiteral("pbtn_ImuSave"));
    m_recordingPath->setObjectName(QStringLiteral("line_ImuSavePath"));
    m_recordingStatus->setObjectName(QStringLiteral("label_ImuSaveStatus"));
    m_table->setObjectName(QStringLiteral("table_ImuStatus"));
    m_status->setWordWrap(true);
    for (int rate : {9600, 19200, 38400, 57600, 115200, 230400})
        m_baud->addItem(QString::number(rate), rate);
    m_baud->setCurrentIndex(m_baud->findData(115200));

    auto *layout = new QVBoxLayout(this);
    auto *connection = new QGroupBox(tr("IMU 串口"), this);
    auto *connectionLayout = new QVBoxLayout(connection);
    auto *controls = new QHBoxLayout;
    controls->addWidget(new QLabel(tr("串口"), connection));
    controls->addWidget(m_port, 1);
    controls->addWidget(m_refresh);
    controls->addWidget(new QLabel(tr("波特率"), connection));
    controls->addWidget(m_baud);
    controls->addWidget(m_start);
    controls->addWidget(m_stop);
    connectionLayout->addLayout(controls);
    connectionLayout->addWidget(m_status);
    layout->addWidget(connection);

    auto *recording = new QGroupBox(tr("数据保存"), this);
    auto *recordingLayout = new QVBoxLayout(recording);
    auto *recordingControls = new QHBoxLayout;
    auto *pathLabel = new QLabel(tr("输出文件"), recording);
    pathLabel->setBuddy(m_recordingPath);
    m_recordingPath->setReadOnly(true);
    m_recordingPath->setPlaceholderText(tr("开始保存时选择 CSV 或 SQLite 文件"));
    m_recordingStatus->setTextFormat(Qt::PlainText);
    m_recordingStatus->setWordWrap(true);
    recordingControls->addWidget(pathLabel);
    recordingControls->addWidget(m_recordingPath, 1);
    recordingControls->addWidget(m_recordingButton);
    recordingLayout->addLayout(recordingControls);
    recordingLayout->addWidget(m_recordingStatus);
    layout->addWidget(recording);

    auto *sensors = new QGroupBox(tr("设备状态与姿态"), this);
    auto *sensorLayout = new QVBoxLayout(sensors);
    sensorLayout->addWidget(m_table);
    layout->addWidget(sensors, 1);
    m_table->setHorizontalHeaderLabels({tr("设备地址"), tr("状态"), tr("横滚 X (°)"),
        tr("俯仰 Y (°)"), tr("偏航 Z (°)"), tr("接收时间")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setAlternatingRowColors(true);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    for (int row = 0; row < m_table->rowCount(); ++row) {
        for (int column = 0; column < ColumnCount; ++column) {
            auto *item = new QTableWidgetItem;
            item->setTextAlignment(Qt::AlignCenter);
            m_table->setItem(row, column, item);
        }
        m_table->item(row, Address)->setText(
            QStringLiteral("0x%1").arg(core::ImuFirstAddress + row, 2, 16, QLatin1Char('0')));
        clearRow(row, tr("未采集"));
    }

    connect(m_refresh, &QPushButton::clicked, this, &ImuAcquisitionView::refreshPorts);
    connect(m_start, &QPushButton::clicked, this, [this] {
        m_portError.clear();
        m_state = State::Opening;
        m_status->setText(tr("正在打开 %1…").arg(m_port->currentData().toString()));
        updateControls();
        emit startRequested(m_port->currentData().toString(), m_baud->currentData().toInt());
    });
    connect(m_stop, &QPushButton::clicked, this, [this] {
        m_state = State::Stopping;
        m_status->setText(tr("正在停止采集…"));
        updateControls();
        emit stopRequested();
    });
    connect(m_recordingButton, &QPushButton::clicked, this,
            [this] { emit recordingRequested(!m_recording); });
    setRecordingState(false, false, {}, {});
    m_status->setText(tr("未采集"));
    refreshPorts();
}

void ImuAcquisitionView::setRecordingState(bool recording, bool pending, const QString &path,
                                          const QString &error) {
    m_recording = recording;
    m_recordingButton->setText(recording ? tr("停止保存") : tr("开始保存"));
    m_recordingButton->setEnabled(!pending);
    if (m_recordingPath->text() != path) {
        m_recordingPath->setText(path);
        m_recordingPath->setToolTip(path);
    }
    if (!error.isEmpty())
        showRecordingError(error);
    else if (pending)
        m_recordingStatus->setText(recording ? tr("正在停止保存…") : tr("正在打开保存文件…"));
    else if (recording)
        m_recordingStatus->setText(tr("保存中"));
    else
        m_recordingStatus->setText(path.isEmpty() ? tr("未保存") : tr("已停止保存"));
}

void ImuAcquisitionView::showRecordingError(const QString &message) {
    m_recordingStatus->setText(message);
}

void ImuAcquisitionView::refreshPorts() {
    const QString previous = m_port->currentData().toString();
    m_port->clear();
    for (const auto &port : QSerialPortInfo::availablePorts()) {
        const QString name = port.portName();
        const QString description = port.description();
        m_port->addItem(description.isEmpty() ? name : tr("%1 — %2").arg(name, description), name);
    }
    const int previousIndex = m_port->findData(previous);
    if (previousIndex >= 0)
        m_port->setCurrentIndex(previousIndex);
    m_port->setToolTip(m_port->count() ? QString() : tr("无可用串口"));
    updateControls();
}

void ImuAcquisitionView::updateControls() {
    const bool stopped = m_state == State::Stopped;
    m_port->setEnabled(stopped);
    m_baud->setEnabled(stopped);
    m_refresh->setEnabled(stopped);
    m_start->setEnabled(stopped && m_port->currentIndex() >= 0);
    m_stop->setEnabled(m_state == State::Collecting);
}

void ImuAcquisitionView::setPortOpen(bool open) {
    m_state = open ? State::Collecting : State::Stopped;
    m_status->setText(open ? tr("%1 · %2 / 8N1 · 采集中")
                                .arg(m_port->currentData().toString(), m_baud->currentText())
                          : (m_portError.isEmpty() ? tr("未采集") : m_portError));
    for (int row = 0; row < m_table->rowCount(); ++row)
        clearRow(row, open ? tr("等待读取") : tr("未采集"));
    updateControls();
}

void ImuAcquisitionView::showError(quint8 address, const QString &message) {
    if (address == 0) {
        m_portError = tr("串口错误：%1").arg(message);
        if (m_state == State::Opening)
            setPortOpen(false);
        else
            m_status->setText(m_portError);
        return;
    }
    if (m_state == State::Collecting && address >= core::ImuFirstAddress &&
        address <= core::ImuLastAddress)
        clearRow(address - core::ImuFirstAddress, tr("无有效响应"), message);
}

void ImuAcquisitionView::clearRow(int row, const QString &status, const QString &detail) {
    m_table->item(row, Status)->setText(status);
    m_table->item(row, Status)->setToolTip(detail);
    for (int column = Roll; column <= ReceivedAt; ++column)
        m_table->item(row, column)->setText(QString(QChar(0x2014)));
}

void ImuAcquisitionView::showSample(quint8 address, const std::array<double, 4> &quaternion,
                                    const QDateTime &receivedAtUtc) {
    if (m_state != State::Collecting || address < core::ImuFirstAddress ||
        address > core::ImuLastAddress)
        return;
    const int row = address - core::ImuFirstAddress;
    const auto angles = eulerDegrees(quaternion);
    m_table->item(row, Status)->setText(tr("在线"));
    m_table->item(row, Status)->setToolTip(QString());
    for (int axis = 0; axis < int(angles.size()); ++axis)
        m_table->item(row, Roll + axis)->setText(QString::number(angles[axis], 'f', 2));
    m_table->item(row, ReceivedAt)->setText(receivedAtUtc.toLocalTime().toString("HH:mm:ss.zzz"));
}

} // namespace classic
} // namespace ui
} // namespace fosd
