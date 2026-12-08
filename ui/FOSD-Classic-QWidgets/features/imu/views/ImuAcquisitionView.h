#pragma once

#include "core/Datamodel/ImuFrame.h"
#include <QWidget>
#include <cmath>

class QCheckBox;
class QComboBox;
class QDateTime;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace fosd {
namespace ui {
namespace classic {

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
    void setRecordingState(bool recording, bool pending, const QString &path, const QString &error);
    void showRecordingError(const QString &message);
    void setMountingOrder(const MountingOrder &order);
    void mountingOrderAccepted(bool changed);
    void showMountingOrderError(const QString &message);
    void setFilterSettings(const FilterSettings &settings);
    void filterSettingsAccepted(bool changed);
    void showFilterSettingsError(const QString &message);

signals:
    void startRequested(const QString &port, int baudRate);
    void stopRequested();
    void recordingRequested(bool enabled);
    void mountingOrderRequested(const MountingOrder &order);
    void filterSettingsRequested(const FilterSettings &settings);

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
    FilterSettings filterDraft() const;
    void setFilterDraft(const FilterSettings &settings);
    void updateFilterControls(const QString &message = {});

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
    QPushButton *m_recordingButton;
    QLineEdit *m_recordingPath;
    QLabel *m_recordingStatus;
    std::array<QComboBox *, core::ImuCount> m_mountingAddresses{};
    QPushButton *m_resetMountingOrder;
    QPushButton *m_saveMountingOrder;
    QLabel *m_mountingStatus;
    QTableWidget *m_table;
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
