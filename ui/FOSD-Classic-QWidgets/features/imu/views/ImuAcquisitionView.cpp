#include "ImuAcquisitionView.h"
#include "ImuOrientationView.h"
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSerialPortInfo>
#include <QSet>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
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
constexpr int MembraneMountingX[MountingColumns] = {125, 375, 625, 875};
constexpr int MembraneMountingY[MountingRows] = {750, 250};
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
      m_movingAverageEnabled(new QCheckBox(tr("均值滤波"), this)),
      m_movingAverageWindow(new QSpinBox(this)),
      m_lowPassEnabled(new QCheckBox(tr("低通滤波"), this)),
      m_lowPassAlpha(new QDoubleSpinBox(this)),
      m_resetFilter(new QPushButton(tr("恢复默认"), this)),
      m_applyFilter(new QPushButton(tr("应用滤波"), this)),
      m_filterStatus(new QLabel(this)),
      m_recordingFormat(new QComboBox(this)),
      m_saveAddress(new QCheckBox(tr("设备地址"), this)),
      m_saveQuaternion(new QCheckBox(tr("四元数"), this)),
      m_recordingButton(new QPushButton(this)), m_recordingPath(new QLineEdit(this)),
      m_recordingStatus(new QLabel(this)),
      m_quickScan(new QPushButton(tr("快速扫描"), this)),
      m_fullScan(new QPushButton(tr("完整扫描"), this)),
      m_openOrientation(new QPushButton(tr("打开独立姿态视图"), this)),
      m_orientationSelector(new QComboBox(this)),
      m_changeOld(new QComboBox(this)), m_changeNew(new QComboBox(this)),
      m_changeAddress(new QPushButton(tr("修改并保存地址"), this)),
      m_deviceStatus(new QLabel(this)),
      m_resetMountingOrder(new QPushButton(tr("恢复默认顺序"), this)),
      m_saveMountingOrder(new QPushButton(tr("保存并应用"), this)),
      m_openMountingOrder(new QPushButton(tr("打开安装顺序标定"), this)),
      m_mountingStatus(new QLabel(this)),
      m_table(new QTableWidget(core::ImuCount, ColumnCount, this)) {
    setObjectName(QStringLiteral("page_ImuAcquisition"));
    setProperty("fosdPanelRoot", true);
    m_port->setObjectName(QStringLiteral("combo_ImuPort"));
    m_baud->setObjectName(QStringLiteral("combo_ImuBaud"));
    m_start->setObjectName(QStringLiteral("pbtn_ImuStart"));
    m_stop->setObjectName(QStringLiteral("pbtn_ImuStop"));
    m_recordingFormat->setObjectName(QStringLiteral("cbox_ImuSaveFormat"));
    m_recordingFormat->addItem(tr("CSV (.csv，按地址分文件)"), int(storage::StorageFormat::Csv));
    m_recordingFormat->addItem(tr("SQLite (.sqlite，按地址分表)"), int(storage::StorageFormat::SQLite));
    m_saveAddress->setObjectName(QStringLiteral("ckbox_ImuSaveAddress"));
    m_saveAddress->setChecked(true);
    m_saveQuaternion->setObjectName(QStringLiteral("ckbox_ImuSaveQuaternion"));
    m_saveQuaternion->setChecked(true);
    m_recordingButton->setObjectName(QStringLiteral("pbtn_ImuSave"));
    m_recordingPath->setObjectName(QStringLiteral("line_ImuSavePath"));
    m_recordingStatus->setObjectName(QStringLiteral("label_ImuSaveStatus"));
    m_table->setObjectName(QStringLiteral("table_ImuStatus"));
    m_status->setWordWrap(true);
    for (int rate : {9600, 19200, 38400, 57600, 115200, 230400})
        m_baud->addItem(QString::number(rate), rate);
    m_baud->setCurrentIndex(m_baud->findData(115200));

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    auto *leftPanel = new QWidget(this);
    auto *leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(8);
    leftPanel->setMinimumWidth(220);
    leftPanel->setMaximumWidth(290);
    leftPanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    auto *centerPanel = new QWidget(this);
    auto *centerLayout = new QVBoxLayout(centerPanel);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(8);
    centerPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *rightPanel = new QWidget(this);
    auto *rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(8);
    rightPanel->setMinimumWidth(260);
    rightPanel->setMaximumWidth(340);
    rightPanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    auto *connection = new QGroupBox(tr("IMU 串口"), leftPanel);
    auto *connectionLayout = new QVBoxLayout(connection);
    auto *connectionForm = new QFormLayout;
    connectionForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    connectionForm->addRow(new QLabel(tr("串口"), connection), m_port);
    connectionForm->addRow(new QLabel(tr("波特率"), connection), m_baud);
    connectionLayout->addLayout(connectionForm);
    auto *connectionButtons = new QHBoxLayout;
    connectionButtons->addWidget(m_refresh);
    connectionButtons->addWidget(m_start, 1);
    connectionButtons->addWidget(m_stop, 1);
    connectionLayout->addLayout(connectionButtons);
    connectionLayout->addWidget(m_status);
    leftLayout->addWidget(connection);

    auto *devices = new QGroupBox(tr("设备发现与地址管理"), leftPanel);
    auto *deviceLayout = new QVBoxLayout(devices);
    auto *scanButtons = new QHBoxLayout;
    scanButtons->addWidget(m_quickScan, 1);
    scanButtons->addWidget(m_fullScan, 1);
    deviceLayout->addLayout(scanButtons);
    auto *addressForm = new QFormLayout;
    addressForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addressForm->addRow(new QLabel(tr("当前地址"), devices), m_changeOld);
    addressForm->addRow(new QLabel(tr("新地址"), devices), m_changeNew);
    deviceLayout->addLayout(addressForm);
    deviceLayout->addWidget(m_changeAddress);
    m_deviceStatus->setWordWrap(true);
    m_deviceStatus->setTextFormat(Qt::PlainText);
    deviceLayout->addWidget(m_deviceStatus);
    leftLayout->addWidget(devices);
    leftLayout->addStretch(1);

    auto *sensors = new QGroupBox(tr("IMU 姿态三维视图"), centerPanel);
    auto *sensorLayout = new QVBoxLayout(sensors);
    auto *orientationControls = new QHBoxLayout;
    orientationControls->addWidget(new QLabel(tr("显示设备"), sensors));
    m_orientationSelector->setObjectName(QStringLiteral("combo_ImuOrientationDevice"));
    m_orientationSelector->setMinimumWidth(120);
    m_orientationSelector->addItem(tr("未连接设备"), -1);
    orientationControls->addWidget(m_orientationSelector);
    orientationControls->addWidget(new QLabel(tr("四元数姿态 · 30 Hz"), sensors));
    orientationControls->addStretch(1);
    m_openOrientation->setObjectName(QStringLiteral("pbtn_ImuOpenOrientation"));
    orientationControls->addWidget(m_openOrientation);
    sensorLayout->addLayout(orientationControls);

    m_orientationScroll = new QScrollArea(sensors);
    m_orientationScroll->setObjectName(QStringLiteral("scroll_ImuOrientation"));
    m_orientationScroll->setWidgetResizable(true);
    m_orientationScroll->setFrameShape(QFrame::NoFrame);
    m_orientationContainer = new QWidget(m_orientationScroll);
    m_orientationLayout = new QVBoxLayout(m_orientationContainer);
    m_orientationLayout->setContentsMargins(0, 0, 0, 0);
    m_orientationLayout->setSpacing(8);
    m_orientationLayout->addStretch(1);
    m_orientationScroll->setWidget(m_orientationContainer);
    sensorLayout->addWidget(m_orientationScroll, 1);
    centerLayout->addWidget(sensors, 3);

    auto *data = new QGroupBox(tr("接收数据显示"), centerPanel);
    auto *dataLayout = new QVBoxLayout(data);
    dataLayout->addWidget(m_table);
    centerLayout->addWidget(data, 2);

    auto *filter = new QGroupBox(tr("IMU 数据滤波"), rightPanel);
    auto *filterLayout = new QVBoxLayout(filter);
    auto *filterForm = new QFormLayout;
    filterForm->addRow(m_movingAverageEnabled, m_movingAverageWindow);
    filterForm->addRow(m_lowPassEnabled, m_lowPassAlpha);
    filterLayout->addLayout(filterForm);
    auto *filterButtons = new QHBoxLayout;
    filterButtons->addWidget(m_resetFilter, 1);
    filterButtons->addWidget(m_applyFilter, 1);
    filterLayout->addLayout(filterButtons);
    m_filterStatus->setObjectName(QStringLiteral("label_ImuFilterStatus"));
    m_filterStatus->setTextFormat(Qt::PlainText);
    m_filterStatus->setWordWrap(true);
    filterLayout->addWidget(m_filterStatus);
    rightLayout->addWidget(filter);

    m_mountingDialog = new QDialog(this);
    m_mountingDialog->setObjectName(QStringLiteral("dialog_ImuMountingOrder"));
    m_mountingDialog->setWindowTitle(tr("IMU 安装顺序标定"));
    m_mountingDialog->setModal(false);
    m_mountingDialog->setMinimumWidth(640);
    auto *mountingDialogLayout = new QVBoxLayout(m_mountingDialog);
    mountingDialogLayout->setContentsMargins(12, 12, 12, 12);

    auto *schemeRow = new QHBoxLayout;
    schemeRow->addWidget(new QLabel(tr("标定方案"), m_mountingDialog));
    m_mountingScheme = new QComboBox(m_mountingDialog);
    m_mountingScheme->setObjectName(QStringLiteral("combo_ImuMountingScheme"));
    m_mountingScheme->addItem(tr("B 样条方案 (800×400 mm，下排→上排)"), 0);
    m_mountingScheme->addItem(tr("1m 薄膜方案 (Lagrange/Q8，上排→下排)"), 1);
    schemeRow->addWidget(m_mountingScheme, 1);
    mountingDialogLayout->addLayout(schemeRow);

    m_mountingHelp = new QLabel(m_mountingDialog);
    m_mountingHelp->setWordWrap(true);
    mountingDialogLayout->addWidget(m_mountingHelp);

    auto *mountingGrid = new QGridLayout;
    mountingGrid->setObjectName(QStringLiteral("grid_ImuMounting"));
    mountingGrid->setHorizontalSpacing(10);
    mountingGrid->setVerticalSpacing(8);
    for (int column = 0; column < MountingColumns; ++column) {
        auto *label = new QLabel(m_mountingDialog);
        m_mountingXLabels[column] = label;
        mountingGrid->addWidget(label, 0, column + 1, Qt::AlignHCenter);
    }
    for (int row = 0; row < MountingRows; ++row) {
        auto *yLabel = new QLabel(m_mountingDialog);
        m_mountingYLabels[row] = yLabel;
        const int gridRow = MountingRows - row;
        mountingGrid->addWidget(yLabel, gridRow, 0);
        for (int column = 0; column < MountingColumns; ++column) {
            const int position = row * MountingColumns + column;
            auto *address = new QComboBox(m_mountingDialog);
            address->setObjectName(QStringLiteral("combo_ImuMounting%1").arg(position + 1));
            for (int device = core::ImuFirstAddress; device <= core::ImuLastAddress; ++device)
                address->addItem(QStringLiteral("0x%1").arg(device, 2, 16, QLatin1Char('0')), device);
            m_mountingAddresses[position] = address;
            mountingGrid->addWidget(address, gridRow, column + 1);
            connect(address, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                    [this] { updateMountingOrderControls(); });
        }
    }
    mountingDialogLayout->addLayout(mountingGrid);
    connect(m_mountingScheme, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                const int scheme = idx == 1 ? 1 : 0;
                if (scheme == m_activeMountingScheme)
                    return;
                m_activeMountingScheme = scheme;
                rebuildMountingOrderLabels();
                setMountingOrderDraft(m_activeMountingScheme == 1
                                          ? m_appliedMembraneMountingOrder
                                          : m_appliedMountingOrder);
                updateMountingOrderControls();
            });
    auto *mountingButtons = new QHBoxLayout;
    m_resetMountingOrder->setObjectName(QStringLiteral("pbtn_ImuMountingReset"));
    m_saveMountingOrder->setObjectName(QStringLiteral("pbtn_ImuMountingApply"));
    auto *cancelMounting = new QPushButton(tr("取消"), m_mountingDialog);
    cancelMounting->setObjectName(QStringLiteral("pbtn_ImuMountingCancel"));
    mountingButtons->addWidget(m_resetMountingOrder, 1);
    mountingButtons->addWidget(m_saveMountingOrder, 1);
    mountingButtons->addWidget(cancelMounting, 1);
    mountingDialogLayout->addLayout(mountingButtons);
    connect(cancelMounting, &QPushButton::clicked, m_mountingDialog, &QDialog::reject);
    connect(m_saveMountingOrder, &QPushButton::clicked, m_mountingDialog, &QDialog::accept);
    connect(m_mountingDialog, &QDialog::rejected, this, [this] {
        setMountingOrderDraft(m_mountingDialogDraftBefore);
        updateMountingOrderControls();
    });

    auto *mounting = new QGroupBox(tr("IMU 安装顺序标定"), rightPanel);
    auto *mountingLayout = new QVBoxLayout(mounting);
    auto *mountingSummary = new QLabel(tr("按模型安装位置配置 8 个 IMU 地址映射。"), mounting);
    mountingSummary->setWordWrap(true);
    mountingLayout->addWidget(mountingSummary);
    m_openMountingOrder->setObjectName(QStringLiteral("pbtn_ImuMountingOpen"));
    mountingLayout->addWidget(m_openMountingOrder);
    m_mountingStatus->setObjectName(QStringLiteral("label_ImuMountingStatus"));
    m_mountingStatus->setWordWrap(true);
    mountingLayout->addWidget(m_mountingStatus);
    rightLayout->addWidget(mounting);

    auto *recording = new QGroupBox(tr("数据保存"), rightPanel);
    auto *recordingLayout = new QVBoxLayout(recording);
    auto *recordingForm = new QFormLayout;
    recordingForm->addRow(new QLabel(tr("存储格式"), recording), m_recordingFormat);
    auto *imuFieldsRow = new QHBoxLayout;
    auto *tsLabel = new QLabel(tr("时间戳(必选)"), recording);
    imuFieldsRow->addWidget(tsLabel);
    imuFieldsRow->addWidget(m_saveAddress);
    imuFieldsRow->addWidget(m_saveQuaternion);
    recordingForm->addRow(new QLabel(tr("存储内容"), recording), imuFieldsRow);
    m_recordingPath->setReadOnly(true);
    m_recordingPath->setPlaceholderText(tr("开始保存时选择 CSV 或 SQLite 文件（按地址独立写入）"));
    recordingForm->addRow(new QLabel(tr("输出文件"), recording), m_recordingPath);
    recordingLayout->addLayout(recordingForm);
    recordingLayout->addWidget(m_recordingButton);
    m_recordingStatus->setTextFormat(Qt::PlainText);
    m_recordingStatus->setWordWrap(true);
    recordingLayout->addWidget(m_recordingStatus);
    rightLayout->addWidget(recording);
    rightLayout->addStretch(1);

    layout->addWidget(leftPanel, 0);
    layout->addWidget(centerPanel, 1);
    layout->addWidget(rightPanel, 0);
    layout->setStretch(0, 0);
    layout->setStretch(1, 1);
    layout->setStretch(2, 0);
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
    const auto emitRecordingOptions = [this] {
        const auto fmt = m_recordingFormat->currentData().toInt() == int(storage::StorageFormat::SQLite)
                             ? storage::StorageFormat::SQLite
                             : storage::StorageFormat::Csv;
        storage::ImuFields fields;
        if (m_saveAddress->isChecked())
            fields |= storage::ImuField::Address;
        if (m_saveQuaternion->isChecked())
            fields |= storage::ImuField::Quaternion;
        emit recordingOptionsChanged(fmt, fields);
    };
    connect(m_recordingFormat, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            emitRecordingOptions);
    connect(m_saveAddress, &QCheckBox::toggled, this, emitRecordingOptions);
    connect(m_saveQuaternion, &QCheckBox::toggled, this, emitRecordingOptions);
    connect(m_quickScan, &QPushButton::clicked, this, [this] { emit scanRequested(false); });
    connect(m_fullScan, &QPushButton::clicked, this, [this] { emit scanRequested(true); });
    connect(m_openOrientation, &QPushButton::clicked, this,
            &ImuAcquisitionView::openOrientationWindow);
    connect(m_openMountingOrder, &QPushButton::clicked, this,
            &ImuAcquisitionView::openMountingOrderDialog);
    connect(m_orientationSelector, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index < 0)
                    return;
                const int address = m_orientationSelector->itemData(index).toInt();
                if (address >= core::ImuFirstAddress && address <= core::ImuLastAddress) {
                    ensureOrientationView(quint8(address));
                    scrollToOrientation(quint8(address));
                }
            });
    connect(m_changeAddress, &QPushButton::clicked, this, [this] {
        emit addressChangeRequested(quint8(m_changeOld->currentData().toInt()),
                                    quint8(m_changeNew->currentData().toInt()));
    });
    connect(m_resetMountingOrder, &QPushButton::clicked, this, [this] {
        setMountingOrderDraft(defaultMountingOrder());
        updateMountingOrderControls();
    });
    connect(m_saveMountingOrder, &QPushButton::clicked, this, [this] {
        m_mountingOrderState = MountingOrderState::Saving;
        updateMountingOrderControls();
        const auto draft = mountingOrderDraft();
        if (m_activeMountingScheme == 1) {
            emit mountingOrdersRequested(m_appliedMountingOrder, draft);
        } else {
            emit mountingOrdersRequested(draft, m_appliedMembraneMountingOrder);
            emit mountingOrderRequested(draft);
        }
    });
    connect(m_movingAverageEnabled, &QCheckBox::toggled, this,
            [this] { updateFilterControls(); });
    connect(m_movingAverageWindow, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this] { updateFilterControls(); });
    connect(m_lowPassEnabled, &QCheckBox::toggled, this,
            [this] { updateFilterControls(); });
    connect(m_lowPassAlpha, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this] { updateFilterControls(); });
    connect(m_resetFilter, &QPushButton::clicked, this, [this] {
        setFilterDraft(FilterSettings{});
        updateFilterControls();
    });
    connect(m_applyFilter, &QPushButton::clicked, this, [this] {
        m_filterState = FilterState::Saving;
        updateFilterControls();
        emit filterSettingsRequested(filterDraft());
    });
    setFilterDraft(FilterSettings{});
    updateFilterControls();
    m_appliedMountingOrder = defaultMountingOrder();
    m_appliedMembraneMountingOrder = defaultMountingOrder();
    rebuildMountingOrderLabels();
    setMountingOrderDraft(m_appliedMountingOrder);
    for (auto *view : m_orientationViews)
        if (view)
            view->setMountingOrder(m_appliedMountingOrder);
    updateMountingOrderControls();
    setRecordingState(false, false, {}, {});
    m_status->setText(tr("未采集"));
    m_deviceStatus->setText(tr("尚未扫描 IMU 设备。"));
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

int ImuAcquisitionView::mountingPositionForGrid(int gridRowIndex, int column) const {
    return gridRowIndex * MountingColumns + column;
}

void ImuAcquisitionView::rebuildMountingOrderLabels() {
    if (!m_mountingDialog)
        return;
    const bool isMembrane = m_activeMountingScheme == 1;
    if (m_mountingHelp) {
        m_mountingHelp->setText(
            isMembrane
                ? tr("1m 薄膜方案（X 0–1000，Y 0–1000 mm，P21 左下角为相对原点）：按先上排（Y 750）后下排（Y 250）、每行从左到右配置 8 个 IMU 地址。")
                : tr("B 样条方案（X 50–850，Y 110–510 mm）：按先下排（Y 210）后上排（Y 410）、每行从左到右配置 8 个 IMU 地址。"));
    }
    const int *xs = isMembrane ? MembraneMountingX : MountingX;
    const int *ys = isMembrane ? MembraneMountingY : MountingY;
    for (int col = 0; col < MountingColumns; ++col) {
        if (m_mountingXLabels[col])
            m_mountingXLabels[col]->setText(tr("X %1").arg(xs[col]));
    }
    auto *grid = m_mountingDialog->findChild<QGridLayout *>(QStringLiteral("grid_ImuMounting"));
    for (int row = 0; row < MountingRows; ++row) {
        // Higher Y is always displayed on the top visual row (gridRow = 1).
        const int gridRow = isMembrane ? (row + 1) : (MountingRows - row);
        if (m_mountingYLabels[row]) {
            m_mountingYLabels[row]->setText(tr("Y %1").arg(ys[row]));
            if (grid)
                grid->addWidget(m_mountingYLabels[row], gridRow, 0);
        }
        for (int col = 0; col < MountingColumns; ++col) {
            const int position = mountingPositionForGrid(row, col);
            auto *combo = m_mountingAddresses[position];
            if (combo) {
                combo->setAccessibleName(tr("X %1，Y %2 的设备地址").arg(xs[col]).arg(ys[row]));
                if (grid)
                    grid->addWidget(combo, gridRow, col + 1);
            }
        }
    }
}

void ImuAcquisitionView::setActiveMountingScheme(int scheme) {
    const int normalized = scheme == 1 ? 1 : 0;
    if (normalized == m_activeMountingScheme)
        return;
    m_activeMountingScheme = normalized;
    if (m_mountingScheme) {
        const QSignalBlocker blocker(m_mountingScheme);
        m_mountingScheme->setCurrentIndex(normalized);
    }
    rebuildMountingOrderLabels();
    setMountingOrderDraft(m_activeMountingScheme == 1
                              ? m_appliedMembraneMountingOrder
                              : m_appliedMountingOrder);
    updateMountingOrderControls();
}

void ImuAcquisitionView::updateMountingOrderControls(const QString &message) {
    const auto draft = mountingOrderDraft();
    QSet<int> addresses;
    for (const int address : draft)
        addresses.insert(address);
    const bool unique = addresses.size() == core::ImuCount;
    const bool editing = m_mountingOrderState == MountingOrderState::Editing;
    const auto &applied = m_activeMountingScheme == 1 ? m_appliedMembraneMountingOrder
                                                      : m_appliedMountingOrder;
    const bool changed = draft != applied;
    m_openMountingOrder->setEnabled(m_mountingOrderState != MountingOrderState::Saving);
    if (m_mountingScheme)
        m_mountingScheme->setEnabled(m_mountingOrderState != MountingOrderState::Saving);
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

void ImuAcquisitionView::openMountingOrderDialog() {
    if (!m_mountingDialog)
        return;
    m_mountingDialogDraftBefore = mountingOrderDraft();
    updateMountingOrderControls();
    m_mountingDialog->show();
    m_mountingDialog->raise();
    m_mountingDialog->activateWindow();
}

void ImuAcquisitionView::setMountingOrder(const MountingOrder &order) {
    setMountingOrders(order, m_appliedMembraneMountingOrder);
}

void ImuAcquisitionView::setMountingOrders(const MountingOrder &bsplineOrder,
                                           const MountingOrder &membraneOrder) {
    m_appliedMountingOrder = bsplineOrder;
    m_appliedMembraneMountingOrder = membraneOrder;
    setMountingOrderDraft(m_activeMountingScheme == 1 ? membraneOrder : bsplineOrder);
    for (auto *view : m_orientationViews)
        if (view)
            view->setMountingOrder(bsplineOrder);
    for (auto *window : m_orientationWindows)
        if (window)
            for (auto *view : window->findChildren<ImuOrientationView *>())
                view->setMountingOrder(bsplineOrder);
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

ImuAcquisitionView::FilterSettings ImuAcquisitionView::filterDraft() const {
    FilterSettings settings;
    settings.movingAverageEnabled = m_movingAverageEnabled->isChecked();
    settings.movingAverageWindow = m_movingAverageWindow->value();
    settings.lowPassEnabled = m_lowPassEnabled->isChecked();
    settings.lowPassAlpha = m_lowPassAlpha->value();
    return settings;
}

void ImuAcquisitionView::setFilterDraft(const FilterSettings &settings) {
    const QSignalBlocker blockMaEnable(m_movingAverageEnabled);
    const QSignalBlocker blockMaWindow(m_movingAverageWindow);
    const QSignalBlocker blockLpEnable(m_lowPassEnabled);
    const QSignalBlocker blockLpAlpha(m_lowPassAlpha);
    m_movingAverageEnabled->setChecked(settings.movingAverageEnabled);
    m_movingAverageWindow->setValue(settings.movingAverageWindow);
    m_lowPassEnabled->setChecked(settings.lowPassEnabled);
    m_lowPassAlpha->setValue(settings.lowPassAlpha);
}

void ImuAcquisitionView::updateFilterControls(const QString &message) {
    const auto draft = filterDraft();
    const bool editing = m_filterState == FilterState::Editing;
    const bool changed = draft != m_appliedFilterSettings;
    m_movingAverageEnabled->setEnabled(editing);
    m_movingAverageWindow->setEnabled(editing && draft.movingAverageEnabled);
    m_lowPassEnabled->setEnabled(editing);
    m_lowPassAlpha->setEnabled(editing && draft.lowPassEnabled);
    m_resetFilter->setEnabled(editing && draft != FilterSettings{});
    m_applyFilter->setEnabled(editing && changed);

    if (!message.isEmpty()) {
        m_filterStatus->setText(message);
    } else if (m_filterState == FilterState::Loading) {
        m_filterStatus->setText(tr("正在加载滤波配置…"));
    } else if (m_filterState == FilterState::Saving) {
        m_filterStatus->setText(tr("正在保存并应用滤波配置…"));
    } else if (changed) {
        m_filterStatus->setText(tr("滤波参数有待应用的修改。"));
    } else {
        QStringList stages;
        if (m_appliedFilterSettings.movingAverageEnabled &&
            m_appliedFilterSettings.movingAverageWindow > 1)
            stages.append(tr("均值滤波(%1 帧)").arg(m_appliedFilterSettings.movingAverageWindow));
        if (m_appliedFilterSettings.lowPassEnabled && m_appliedFilterSettings.lowPassAlpha < 1.0)
            stages.append(tr("低通滤波(α=%1)")
                              .arg(m_appliedFilterSettings.lowPassAlpha, 0, 'f', 2));
        m_filterStatus->setText(stages.isEmpty()
                                    ? tr("当前滤波：直通（未启用滤波）")
                                    : tr("当前滤波链路：%1").arg(stages.join(tr(" → "))));
    }
}

void ImuAcquisitionView::setFilterSettings(const FilterSettings &settings) {
    m_appliedFilterSettings = settings;
    setFilterDraft(settings);
    if (m_filterState == FilterState::Loading)
        m_filterState = FilterState::Editing;
    updateFilterControls();
}

void ImuAcquisitionView::filterSettingsAccepted(bool changed) {
    m_filterState = FilterState::Editing;
    updateFilterControls(changed ? tr("滤波参数已保存并生效，滤波状态已重置。")
                                 : tr("滤波参数已保存。"));
}

void ImuAcquisitionView::showFilterSettingsError(const QString &message) {
    const bool loading = m_filterState == FilterState::Loading;
    m_filterState = FilterState::Editing;
    updateFilterControls(loading ? tr("加载滤波配置失败：%1").arg(message)
                                 : tr("保存滤波配置失败：%1").arg(message));
}

void ImuAcquisitionView::setRecordingOptions(storage::StorageFormat format,
                                             storage::ImuFields fields) {
    const QSignalBlocker f(m_recordingFormat);
    const QSignalBlocker a(m_saveAddress);
    const QSignalBlocker q(m_saveQuaternion);
    m_recordingFormat->setCurrentIndex(m_recordingFormat->findData(int(format)));
    m_saveAddress->setChecked(fields.testFlag(storage::ImuField::Address));
    m_saveQuaternion->setChecked(fields.testFlag(storage::ImuField::Quaternion));
}

void ImuAcquisitionView::setRecordingState(bool recording, bool pending, const QString &path,
                                          const QString &error, bool blockedByReplay) {
    m_recording = recording;
    const bool editable = !recording && !pending && !blockedByReplay;
    m_recordingFormat->setEnabled(editable);
    m_saveAddress->setEnabled(editable);
    m_saveQuaternion->setEnabled(editable);
    m_recordingButton->setText(recording ? tr("停止保存") : tr("开始保存"));
    m_recordingButton->setEnabled(!pending && (recording || !blockedByReplay));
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
    else if (blockedByReplay)
        m_recordingStatus->setText(tr("回放期间禁止录制"));
    else
        m_recordingStatus->setText(path.isEmpty() ? tr("未保存") : tr("已停止保存"));
}

void ImuAcquisitionView::showRecordingError(const QString &message) {
    m_recordingStatus->setText(message);
}

void ImuAcquisitionView::showScanResult(const QList<fosd::protocol::ImuDeviceInfo> &devices) {
    QStringList rows;
    m_connectedAddresses.clear();
    for (const auto &device : devices) {
        if (device.address >= core::ImuFirstAddress && device.address <= core::ImuLastAddress)
            m_connectedAddresses.insert(device.address);
        rows << tr("0x%1 @ %2 bit/s%s")
                    .arg(device.address, 2, 16, QLatin1Char('0'))
                    .arg(device.baudRate)
                    .arg(tr("，串口 %1%2").arg(device.portName,
                        device.uniqueId.isEmpty() ? QString() : tr("，编号 %1").arg(device.uniqueId)));
    }
    const QSignalBlocker blocker(m_orientationSelector);
    const int selected = m_orientationSelector->currentData().toInt();
    m_orientationSelector->clear();
    for (int address = core::ImuFirstAddress; address <= core::ImuLastAddress; ++address)
        if (m_connectedAddresses.contains(address))
            m_orientationSelector->addItem(QStringLiteral("0x%1")
                                               .arg(address, 2, 16, QLatin1Char('0')), address);
    if (m_orientationSelector->count() == 0)
        m_orientationSelector->addItem(tr("未连接设备"), -1);
    else {
        const int index = m_orientationSelector->findData(selected);
        m_orientationSelector->setCurrentIndex(index >= 0 ? index : 0);
    }
    m_deviceStatus->setText(rows.isEmpty() ? tr("未发现响应设备。")
                                           : tr("发现 %1 个设备：%2").arg(rows.size()).arg(rows.join(tr("；"))));
}

void ImuAcquisitionView::showScanError(const QString &message) {
    m_deviceStatus->setText(tr("扫描失败：%1").arg(message));
}

void ImuAcquisitionView::showAddressChangeResult(bool success, const QString &message) {
    m_deviceStatus->setText(success ? tr("地址修改成功：%1").arg(message)
                                    : tr("地址修改失败：%1").arg(message));
}

void ImuAcquisitionView::openOrientationWindow() {
    auto *window = new QWidget;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowFlag(Qt::Window, true);
    window->setWindowTitle(tr("IMU 姿态视图"));
    auto *layout = new QVBoxLayout(window);
    layout->setContentsMargins(8, 8, 8, 8);
    auto *scroll = new QScrollArea(window);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *container = new QWidget(scroll);
    auto *views = new QVBoxLayout(container);
    views->setContentsMargins(0, 0, 0, 0);
    views->setSpacing(8);
    views->addStretch(1);
    scroll->setWidget(container);
    layout->addWidget(scroll);

    const int selectedAddress = m_orientationSelector->currentData().toInt();
    if (selectedAddress >= core::ImuFirstAddress && selectedAddress <= core::ImuLastAddress) {
        auto *view = new ImuOrientationView(container);
        view->setDeviceAddress(quint8(selectedAddress));
        view->setMountingOrder(m_appliedMountingOrder);
        const int index = selectedAddress - core::ImuFirstAddress;
        if (m_hasLatestQuaternion[size_t(index)])
            view->updatePose(quint8(selectedAddress), m_latestQuaternions[size_t(index)]);
        connect(view, &ImuOrientationView::closeRequested, window,
                [view, views](quint8) {
                    views->removeWidget(view);
                    view->deleteLater();
                });
        views->insertWidget(views->count() - 1, view);
        view->show();
    }

    m_orientationWindows.append(window);
    connect(window, &QObject::destroyed, this, [this, window] {
        m_orientationWindows.removeAll(window);
    });
    window->resize(760, 760);
    window->show();
}

void ImuAcquisitionView::updateOrientationViews(quint8 address,
                                                const std::array<double, 4> &quaternion) {
    for (auto *view : m_orientationViews)
        if (view)
            view->updatePose(address, quaternion);
    for (auto *window : m_orientationWindows)
        if (window)
            for (auto *view : window->findChildren<ImuOrientationView *>())
                view->updatePose(address, quaternion);
}

void ImuAcquisitionView::updateOrientationSelector(quint8 address) {
    if (address < core::ImuFirstAddress || address > core::ImuLastAddress)
        return;
    m_connectedAddresses.insert(address);
    const int current = m_orientationSelector->currentData().toInt();
    const QSignalBlocker blocker(m_orientationSelector);
    m_orientationSelector->clear();
    for (int device = core::ImuFirstAddress; device <= core::ImuLastAddress; ++device)
        if (m_connectedAddresses.contains(device))
            m_orientationSelector->addItem(QStringLiteral("0x%1")
                                               .arg(device, 2, 16, QLatin1Char('0')), device);
    if (m_orientationSelector->count() == 0) {
        m_orientationSelector->addItem(tr("未连接设备"), -1);
        return;
    }
    const int index = m_orientationSelector->findData(current >= 0 ? current : int(address));
    m_orientationSelector->setCurrentIndex(index >= 0 ? index : 0);
}

void ImuAcquisitionView::ensureOrientationView(quint8 address) {
    if (address < core::ImuFirstAddress || address > core::ImuLastAddress ||
        !m_orientationLayout)
        return;
    const size_t index = size_t(address - core::ImuFirstAddress);
    if (m_orientationViews[index])
        return;

    auto *view = new ImuOrientationView(m_orientationContainer);
    view->setDeviceAddress(address);
    view->setMountingOrder(m_appliedMountingOrder);
    if (m_hasLatestQuaternion[index])
        view->updatePose(address, m_latestQuaternions[index]);
    connect(view, &ImuOrientationView::closeRequested, this,
            &ImuAcquisitionView::removeOrientationView);
    m_orientationViews[index] = view;
    m_orientationLayout->insertWidget(m_orientationLayout->count() - 1, view);
    view->show();
}

void ImuAcquisitionView::removeOrientationView(quint8 address) {
    if (address < core::ImuFirstAddress || address > core::ImuLastAddress)
        return;
    const size_t index = size_t(address - core::ImuFirstAddress);
    auto *view = m_orientationViews[index];
    if (!view)
        return;
    m_orientationViews[index] = nullptr;
    if (m_orientationLayout)
        m_orientationLayout->removeWidget(view);
    view->deleteLater();
}

void ImuAcquisitionView::scrollToOrientation(quint8 address) {
    if (address < core::ImuFirstAddress || address > core::ImuLastAddress)
        return;
    ensureOrientationView(address);
    auto *view = m_orientationViews[size_t(address - core::ImuFirstAddress)];
    if (view)
        m_orientationScroll->ensureWidgetVisible(view);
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
    m_latestQuaternions[size_t(row)] = quaternion;
    m_hasLatestQuaternion[size_t(row)] = true;
    updateOrientationSelector(address);
    updateOrientationViews(address, quaternion);
}

} // namespace classic
} // namespace ui
} // namespace fosd
