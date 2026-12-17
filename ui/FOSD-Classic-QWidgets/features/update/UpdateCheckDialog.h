#pragma once

#include "FOSD-Classic-QWidgets/features/update/UpdateManifest.h"
#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"

#include <QDialog>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QLabel;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QEvent;

namespace fosd {
namespace ui {
namespace classic {

class UpdateCheckDialog final : public QDialog {
    Q_OBJECT
public:
    explicit UpdateCheckDialog(const UpdatePreferences &preferences,
                               const QString &currentVersion, bool startup,
                               QWidget *parent = nullptr);

    bool updateStarted() const { return m_updateStarted; }

signals:
    void updateLaunched();

private slots:
    void beginCheck();
    void finishCheck(QNetworkReply *reply);
    void checkTimedOut();
    void startUpdate();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void syncTheme();
    void setStatus(const QString &text, bool error = false);
    void skipStartupCheck();
    void showManifest(const QByteArray &body);
#ifdef Q_OS_WIN
    void checkWindowsHttps(const QUrl &url);
#endif
    bool launchUpdater(QString *error) const;

    UpdatePreferences m_preferences;
    QString m_currentVersion;
    bool m_startup = false;
    bool m_updateStarted = false;
    bool m_statusIsError = false;
    int m_redirectCount = 0;
    QUrl m_initialManifestUrl;
    UpdateManifest m_manifest;
    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QProcess *m_manifestProcess = nullptr;
    QTimer *m_timeout = nullptr;
    QWidget *m_themeSource = nullptr;
    bool m_themeUpdatePending = false;
    QLabel *m_status = nullptr;
    QLabel *m_versions = nullptr;
    QPlainTextEdit *m_notes = nullptr;
    QPushButton *m_updateButton = nullptr;
};

} // namespace classic
} // namespace ui
} // namespace fosd
