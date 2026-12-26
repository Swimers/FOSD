#pragma once

#include "core/models/ImuFrame.h"
#include "protocol/ProtocolControl.h"
#include <QWidget>
#include <QList>
#include <QSet>
#include <array>
#include <cmath>
#include <memory>

class QCheckBox;
class QComboBox;
class QDateTime;
class QDoubleSpinBox;
class QDialog;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QTableWidget;
class QVBoxLayout;

namespace fosd {
namespace ui {
namespace classic {

class ImuOrientationView;

class ImuAcquisitionView final : public QWidget {
    Q_OBJECT
public:
    using MountingOrder = std::array<int, core::ImuCount>;
    struct FilterSettings {
        bool movingAverageEnabled = true;
        int movingAverageWindow = 5;
        bool lowPassEnabled = true;
        double lowPassAlpha = 0.3;

        bool operator==(const FilterSettings &other) const {
            return movingAverageEnabled == other.movingAverageEnabled &&
                   movingAverageWindow == other.movingAverageWindow &&
                   lowPassEnabled == other.lowPassEnabled &&
                   std::abs(lowPassAlpha - other.lowPassAlpha) < 1e-9;
        }
        bool operator!=(const FilterSettings &other) const {
            return !(*this == other);
        }
    };

    explicit ImuAcquisitionView(QWidget *parent = nullptr);
    void setPortOpen(bool open);
    void showError(quint8 address, const QString &message);
    void showSample(quint8 address, const std::array<double, 4> &quaternion,
                    const QDateTime &receivedAtUtc);
    void setRecordingState(bool recording, bool pending, const QString &path, const QString &error,
                           bool blockedByReplay = false);
    void setRecordingOptions(storage::StorageFormat format, storage::ImuFields fields);
    void showRecordingError(const QString &message);
    void setMountingOrder(const MountingOrder &order);
    void setMountingOrders(const MountingOrder &bsplineOrder, const MountingOrder &membraneOrder);
    void setActiveMountingScheme(int scheme);
    void mountingOrderAccepted(bool changed);
    void showMountingOrderError(const QString &message);
    void setFilterSettings(const FilterSettings &settings);
    void filterSettingsAccepted(bool changed);
    void showFilterSettingsError(const QString &message);
    void showScanResult(const QList<fosd::protocol::ImuDeviceInfo> &devices);
    void showScanError(const QString &message);
    void showAddressChangeResult(bool success, const QString &message);

signals:
    void startRequested(const QString &port, int baudRate);
    void stopRequested();
    void recordingRequested(bool enabled);
    void recordingOptionsChanged(fosd::storage::StorageFormat format,
                                 fosd::storage::ImuFields fields);
    void mountingOrderRequested(const MountingOrder &order);
    void mountingOrdersRequested(const MountingOrder &bsplineOrder, const MountingOrder &membraneOrder);
    void filterSettingsRequested(const FilterSettings &settings);
    void scanRequested(bool fullScan);
    void addressChangeRequested(quint8 currentAddress, quint8 newAddress);

private:
    enum class State { Stopped, Opening, Collecting, Stopping };
    enum class MountingOrderState { Loading, Editing, Saving };
    enum class FilterState { Loading, Editing, Saving };
    enum Column { Address, Status, Roll, Pitch, Yaw, ReceivedAt, ColumnCount };

    void refreshPorts();
    void updateControls();
    void clearRow(int row, const QString &status, const QString &detail = QString());
    MountingOrder mountingOrderDraft() const;
    void setMountingOrderDraft(const MountingOrder &order);
    void updateMountingOrderControls(const QString &message = {});
    void rebuildMountingOrderLabels();
    int mountingPositionForGrid(int gridRowIndex, int column) const;
    FilterSettings filterDraft() const;
    void setFilterDraft(const FilterSettings &settings);
    void updateFilterControls(const QString &message = {});
    void openMountingOrderDialog();
    void updateOrientationViews(quint8 address, const std::array<double, 4> &quaternion);
    void updateOrientationSelector(quint8 address);
    void scrollToOrientation(quint8 address);
    void ensureOrientationView(quint8 address);
    void removeOrientationView(quint8 address);
    void openOrientationWindow();

    QComboBox *m_port;
    QComboBox *m_baud;
    QPushButton *m_refresh;
    QPushButton *m_start;
    QPushButton *m_stop;
    QLabel *m_status;
    QCheckBox *m_movingAverageEnabled;
    QSpinBox *m_movingAverageWindow;
    QCheckBox *m_lowPassEnabled;
    QDoubleSpinBox *m_lowPassAlpha;
    QPushButton *m_resetFilter;
    QPushButton *m_applyFilter;
    QLabel *m_filterStatus;
    QComboBox *m_recordingFormat = nullptr;
    QCheckBox *m_saveAddress = nullptr;
    QCheckBox *m_saveQuaternion = nullptr;
    QPushButton *m_recordingButton;
    QLineEdit *m_recordingPath;
    QLabel *m_recordingStatus;
    QPushButton *m_quickScan;
    QPushButton *m_fullScan;
    QPushButton *m_openOrientation;
    QComboBox *m_orientationSelector;
    QComboBox *m_changeOld;
    QComboBox *m_changeNew;
    QPushButton *m_changeAddress;
    QLabel *m_deviceStatus;
    std::array<QComboBox *, core::ImuCount> m_mountingAddresses{};
    std::array<QLabel *, 4> m_mountingXLabels{};
    std::array<QLabel *, 2> m_mountingYLabels{};
    QComboBox *m_mountingScheme = nullptr;
    QLabel *m_mountingHelp = nullptr;
    QPushButton *m_resetMountingOrder;
    QPushButton *m_saveMountingOrder;
    QPushButton *m_openMountingOrder;
    QDialog *m_mountingDialog = nullptr;
    MountingOrder m_mountingDialogDraftBefore{};
    MountingOrder m_appliedMembraneMountingOrder{};
    int m_activeMountingScheme = 0; // 0 = BSpline 800x400, 1 = Membrane 1000x1000
    QLabel *m_mountingStatus;
    QTableWidget *m_table;
    QScrollArea *m_orientationScroll = nullptr;
    QWidget *m_orientationContainer = nullptr;
    QVBoxLayout *m_orientationLayout = nullptr;
    std::array<ImuOrientationView *, core::ImuCount> m_orientationViews{};
    std::array<std::array<double, 4>, core::ImuCount> m_latestQuaternions{};
    std::array<bool, core::ImuCount> m_hasLatestQuaternion{};
    QList<QWidget *> m_orientationWindows;
    QSet<int> m_connectedAddresses;
    State m_state = State::Stopped;
    bool m_recording = false;
    QString m_portError;
    MountingOrder m_appliedMountingOrder{};
    MountingOrderState m_mountingOrderState = MountingOrderState::Loading;
    FilterSettings m_appliedFilterSettings{};
    FilterState m_filterState = FilterState::Loading;
};

} // namespace classic
} // namespace ui
} // namespace fosd
