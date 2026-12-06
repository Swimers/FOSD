#include "ImuAcquisitionView.h"
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSerialPortInfo>
#include <QSet>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtMath>
#include <cmath>

namespace fosd {
namespace ui {
namespace classic {
namespace {
constexpr int MountingColumns = 4;
constexpr int MountingRows = 2;
constexpr int MountingX[MountingColumns] = {150, 350, 550, 750};
constexpr int MountingY[MountingRows] = {210, 410};
static_assert(MountingColumns * MountingRows == core::ImuCount, "Expected a 4 by 2 mounting grid");

ImuAcquisitionView::MountingOrder defaultMountingOrder() {
    ImuAcquisitionView::MountingOrder order{};
    for (int i = 0; i < core::ImuCount; ++i)
        order[i] = core::ImuFirstAddress + i;
    return order;
}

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
      m_resetMountingOrder(new QPushButton(tr("恢复默认顺序"), this)),
      m_saveMountingOrder(new QPushButton(tr("保存并应用"), this)),
      m_mountingStatus(new QLabel(this)),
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

    auto *mounting = new QGroupBox(tr("IMU 安装顺序标定"), this);
    auto *mountingLayout = new QVBoxLayout(mounting);
    auto *mountingGrid = new QGridLayout;
    for (int column = 0; column < MountingColumns; ++column) {
        auto *label = new QLabel(tr("X %1 mm").arg(MountingX[column]), mounting);
        mountingGrid->addWidget(label, 0, column + 1, Qt::AlignHCenter);
        mountingGrid->setColumnStretch(column + 1, 1);
    }
    for (int row = 0; row < MountingRows; ++row) {
        // Show high Y above low Y. The solver takes the low-Y row first.
        const int gridRow = MountingRows - row;
        mountingGrid->addWidget(new QLabel(tr("Y %1 mm").arg(MountingY[row]), mounting), gridRow, 0);
        for (int column = 0; column < MountingColumns; ++column) {
            const int position = row * MountingColumns + column;
            auto *address = new QComboBox(mounting);
            address->setObjectName(QStringLiteral("combo_ImuMounting%1").arg(position + 1));
            address->setAccessibleName(tr("X %1 mm，Y %2 mm 的设备地址")
                                           .arg(MountingX[column]).arg(MountingY[row]));
            for (int device = core::ImuFirstAddress; device <= core::ImuLastAddress; ++device)
                address->addItem(QStringLiteral("0x%1").arg(device, 2, 16, QLatin1Char('0')), device);
            m_mountingAddresses[position] = address;
            mountingGrid->addWidget(address, gridRow, column + 1);
            connect(address, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                    [this] { updateMountingOrderControls(); });
        }
    }
    mountingLayout->addLayout(mountingGrid);
    auto *mountingControls = new QHBoxLayout;
    m_mountingStatus->setObjectName(QStringLiteral("label_ImuMountingStatus"));
    m_mountingStatus->setTextFormat(Qt::PlainText);
    m_mountingStatus->setWordWrap(true);
    m_resetMountingOrder->setObjectName(QStringLiteral("pbtn_ImuMountingReset"));
    m_saveMountingOrder->setObjectName(QStringLiteral("pbtn_ImuMountingApply"));
    mountingControls->addWidget(m_mountingStatus, 1);
    mountingControls->addWidget(m_resetMountingOrder);
    mountingControls->addWidget(m_saveMountingOrder);
    mountingLayout->addLayout(mountingControls);
    layout->addWidget(mounting);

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
    connect(m_resetMountingOrder, &QPushButton::clicked, this, [this] {
        setMountingOrderDraft(defaultMountingOrder());
        updateMountingOrderControls();
    });
    connect(m_saveMountingOrder, &QPushButton::clicked, this, [this] {
        m_mountingOrderState = MountingOrderState::Saving;
        updateMountingOrderControls();
        emit mountingOrderRequested(mountingOrderDraft());
    });
    setMountingOrderDraft(defaultMountingOrder());
    updateMountingOrderControls();
    setRecordingState(false, false, {}, {});
    m_status->setText(tr("未采集"));
    refreshPorts();
}

ImuAcquisitionView::MountingOrder ImuAcquisitionView::mountingOrderDraft() const {
    MountingOrder order{};
    for (int i = 0; i < core::ImuCount; ++i)
        order[i] = m_mountingAddresses[i]->currentData().toInt();
    return order;
}

void ImuAcquisitionView::setMountingOrderDraft(const MountingOrder &order) {
    for (int i = 0; i < core::ImuCount; ++i) {
        auto *combo = m_mountingAddresses[i];
        const QSignalBlocker blocker(combo);
        combo->setCurrentIndex(combo->findData(order[i]));
    }
}

void ImuAcquisitionView::updateMountingOrderControls(const QString &message) {
    const auto draft = mountingOrderDraft();
    QSet<int> addresses;
    for (const int address : draft)
        addresses.insert(address);
    const bool unique = addresses.size() == core::ImuCount;
    const bool editing = m_mountingOrderState == MountingOrderState::Editing;
    const bool changed = draft != m_appliedMountingOrder;
    for (auto *combo : m_mountingAddresses)
        combo->setEnabled(editing);
    m_resetMountingOrder->setEnabled(editing && draft != defaultMountingOrder());
    m_saveMountingOrder->setEnabled(editing && unique && changed);

    if (!message.isEmpty())
        m_mountingStatus->setText(message);
    else if (m_mountingOrderState == MountingOrderState::Loading)
        m_mountingStatus->setText(tr("正在加载安装顺序…"));
    else if (m_mountingOrderState == MountingOrderState::Saving)
        m_mountingStatus->setText(tr("正在保存安装顺序…"));
    else if (!unique)
        m_mountingStatus->setText(tr("每个设备地址只能使用一次。"));
    else if (changed)
        m_mountingStatus->setText(tr("安装顺序有待应用的修改。"));
    else
        m_mountingStatus->setText(tr("当前设置已应用。"));
}

void ImuAcquisitionView::setMountingOrder(const MountingOrder &order) {
    m_appliedMountingOrder = order;
    setMountingOrderDraft(order);
    if (m_mountingOrderState == MountingOrderState::Loading)
        m_mountingOrderState = MountingOrderState::Editing;
    updateMountingOrderControls();
}

void ImuAcquisitionView::mountingOrderAccepted(bool changed) {
    m_mountingOrderState = MountingOrderState::Editing;
    updateMountingOrderControls(changed
        ? tr("安装顺序已保存。相对位移模式需重新采集 IMU 参考帧。")
        : tr("安装顺序已保存。"));
}

void ImuAcquisitionView::showMountingOrderError(const QString &message) {
    const bool loading = m_mountingOrderState == MountingOrderState::Loading;
    m_mountingOrderState = MountingOrderState::Editing;
    updateMountingOrderControls(loading ? tr("加载安装顺序失败：%1").arg(message)
                                       : tr("保存安装顺序失败：%1").arg(message));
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
