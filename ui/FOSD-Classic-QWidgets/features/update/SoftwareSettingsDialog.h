#pragma once

#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"

#include <QDialog>
#include "logging/interfaces/LoggingTypes.h"
#include "config/interfaces/CoreParameters.h"

class QListWidget;
class QStackedWidget;
class QLineEdit;
class QSpinBox;
class QCheckBox;
class QComboBox;

namespace fosd {
namespace ui {
namespace classic {

class SoftwareSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SoftwareSettingsDialog(QWidget *parent = nullptr);
    bool exportDiagnosticsToPath(const QString &zipPath, bool includeCrashDumps,
                                 fosd::logging::DiagnosticExportResult *outResult = nullptr);

signals:
    void updateLaunched();

private slots:
    void saveAndClose();
    void checkForUpdates();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void syncTheme();
    UpdatePreferences draftPreferences() const;

    bool m_themeUpdatePending = false;
    QListWidget *m_navigation = nullptr;
    QStackedWidget *m_pages = nullptr;
    QLineEdit *m_manifestUrl = nullptr;
    QSpinBox *m_timeout = nullptr;
    QCheckBox *m_autoCheck = nullptr;
    QCheckBox *m_allowHttp = nullptr;
    QCheckBox *m_loggingEnabled = nullptr;
    QComboBox *m_loggingLevel = nullptr;
    QSpinBox *m_loggingRetention = nullptr;
    QCheckBox *m_loggingCrashDump = nullptr;
    QCheckBox *m_includeCrashes = nullptr;
    fosd::logging::LoggingParameters m_loggingParameters;
};

} // namespace classic
} // namespace ui
} // namespace fosd
