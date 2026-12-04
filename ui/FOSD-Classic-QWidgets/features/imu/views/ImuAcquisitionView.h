#pragma once

#include <QWidget>
#include <array>

class QComboBox;
class QDateTime;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace fosd {
namespace ui {
namespace classic {

class ImuAcquisitionView final : public QWidget {
    Q_OBJECT
public:
    explicit ImuAcquisitionView(QWidget *parent = nullptr);
    void setPortOpen(bool open);
    void showError(quint8 address, const QString &message);
    void showSample(quint8 address, const std::array<double, 4> &quaternion,
                    const QDateTime &receivedAtUtc);
    void setRecordingState(bool recording, bool pending, const QString &path, const QString &error);
    void showRecordingError(const QString &message);

signals:
    void startRequested(const QString &port, int baudRate);
    void stopRequested();
    void recordingRequested(bool enabled);

private:
    enum class State { Stopped, Opening, Collecting, Stopping };
    enum Column { Address, Status, Roll, Pitch, Yaw, ReceivedAt, ColumnCount };

    void refreshPorts();
    void updateControls();
    void clearRow(int row, const QString &status, const QString &detail = QString());

    QComboBox *m_port;
    QComboBox *m_baud;
    QPushButton *m_refresh;
    QPushButton *m_start;
    QPushButton *m_stop;
    QLabel *m_status;
    QPushButton *m_recordingButton;
    QLineEdit *m_recordingPath;
    QLabel *m_recordingStatus;
    QTableWidget *m_table;
    State m_state = State::Stopped;
    bool m_recording = false;
    QString m_portError;
};

} // namespace classic
} // namespace ui
} // namespace fosd
