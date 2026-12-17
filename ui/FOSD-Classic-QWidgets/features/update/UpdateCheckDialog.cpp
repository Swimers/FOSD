#include "FOSD-Classic-QWidgets/features/update/UpdateCheckDialog.h"

#include <QCoreApplication>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QGuiApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace fosd {
namespace ui {
namespace classic {
namespace {
QLabel *makeHeading(const QString &text, QWidget *parent) {
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("updateDialogHeading"));
    return label;
}

QPushButton *makeButton(const QString &text, const QString &objectName, QWidget *parent) {
    auto *button = new QPushButton(text, parent);
    button->setObjectName(objectName);
    button->setMinimumHeight(36);
    return button;
}
} // namespace

UpdateCheckDialog::UpdateCheckDialog(const UpdatePreferences &preferences,
                                     const QString &currentVersion, bool startup,
                                     QWidget *parent)
    : QDialog(parent), m_preferences(preferences), m_currentVersion(currentVersion),
      m_startup(startup), m_network(new QNetworkAccessManager(this)), m_timeout(new QTimer(this)) {
    setObjectName(QStringLiteral("updateCheckDialog"));
    setWindowTitle(startup ? tr("启动前更新检查") : tr("检查软件更新"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setModal(true);
    setMinimumWidth(500);
    resize(560, 380);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 22, 24, 20);
    outer->setSpacing(14);
    outer->addWidget(makeHeading(startup ? tr("检查软件更新") : tr("软件更新"), this));
    auto *summary = new QLabel(tr("当前版本：%1").arg(currentVersion), this);
    summary->setObjectName(QStringLiteral("updateDialogSummary"));
    outer->addWidget(summary);

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("updateCard"));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(18, 16, 18, 16);
    cardLayout->setSpacing(10);
    m_status = new QLabel(card);
    m_status->setObjectName(QStringLiteral("updateDialogStatus"));
    m_status->setWordWrap(true);
    m_versions = new QLabel(card);
    m_versions->setObjectName(QStringLiteral("updateDialogVersions"));
    m_versions->setWordWrap(true);
    m_notes = new QPlainTextEdit(card);
    m_notes->setObjectName(QStringLiteral("updateReleaseNotes"));
    m_notes->setReadOnly(true);
    m_notes->setPlaceholderText(tr("发行说明将在检查到新版本后显示。"));
    m_notes->setMaximumHeight(150);
    cardLayout->addWidget(m_status);
    cardLayout->addWidget(m_versions);
    cardLayout->addWidget(m_notes, 1);
    outer->addWidget(card, 1);

    auto *actions = new QHBoxLayout;
    actions->addStretch(1);
    auto *ignoreButton = makeButton(startup ? tr("忽略并启动") : tr("关闭"),
                                    QStringLiteral("ignoreUpdateButton"), this);
    m_updateButton = makeButton(tr("立即更新"), QStringLiteral("updateNowButton"), this);
    m_updateButton->setEnabled(false);
    actions->addWidget(ignoreButton);
    actions->addWidget(m_updateButton);
    outer->addLayout(actions);

    connect(ignoreButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] {
        m_timeout->stop();
        if (m_manifestProcess) {
            auto *process = m_manifestProcess;
            m_manifestProcess = nullptr;
            process->kill();
        }
    });
    connect(m_updateButton, &QPushButton::clicked, this, &UpdateCheckDialog::startUpdate);
    connect(m_network, &QNetworkAccessManager::finished, this, &UpdateCheckDialog::finishCheck);
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, &UpdateCheckDialog::checkTimedOut);
    m_themeSource = parent ? parent->window() : nullptr;
    if (m_themeSource)
        m_themeSource->installEventFilter(this);
    syncTheme();
    QTimer::singleShot(0, this, &UpdateCheckDialog::beginCheck);
}

bool UpdateCheckDialog::eventFilter(QObject *watched, QEvent *event) {
    const bool themePropertyChanged = event->type() == QEvent::DynamicPropertyChange &&
        static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "fosdThemePalette";
    if (watched == m_themeSource &&
        (themePropertyChanged || event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) &&
        !m_themeUpdatePending) {
        m_themeUpdatePending = true;
        QTimer::singleShot(0, this, [this] {
            m_themeUpdatePending = false;
            syncTheme();
        });
    }
    return QDialog::eventFilter(watched, event);
}

void UpdateCheckDialog::syncTheme() {
    const QVariant theme = m_themeSource ? m_themeSource->property("fosdThemePalette") : QVariant();
    const QPalette colors = theme.canConvert<QPalette>() ? theme.value<QPalette>()
        : m_themeSource ? m_themeSource->palette() : QGuiApplication::palette();
    const bool dark = colors.color(QPalette::Window).lightness() < 128;
    setPalette(colors);
    QString style = QStringLiteral(
        "QDialog#updateCheckDialog { background-color:@window; color:@text; }"
        "QDialog#updateCheckDialog QWidget { color:@text; background-color:transparent; font-family:'Microsoft YaHei UI','Segoe UI',sans-serif; font-size:13px; }"
        "QDialog#updateCheckDialog QLabel#updateDialogHeading { font-size:20px; font-weight:600; color:@text; }"
        "QDialog#updateCheckDialog QLabel#updateDialogSummary { color:@muted; }"
        "QDialog#updateCheckDialog QFrame#updateCard { background-color:@card; border:1px solid @border; border-radius:10px; }"
        "QDialog#updateCheckDialog QLabel#updateDialogStatus { color:@muted; }"
        "QDialog#updateCheckDialog QLabel#updateDialogVersions { color:@text; }"
        "QDialog#updateCheckDialog QPlainTextEdit#updateReleaseNotes { color:@text; background-color:@base; border:1px solid @border; border-radius:5px; padding:6px; selection-background-color:@accent; selection-color:#ffffff; }"
        "QDialog#updateCheckDialog QPushButton { color:@text; border:1px solid @border; border-radius:6px; padding:6px 16px; background-color:@button; min-height:36px; }"
        "QDialog#updateCheckDialog QPushButton:hover { background-color:@hover; }"
        "QDialog#updateCheckDialog QPushButton#updateNowButton { color:#ffffff; background-color:#1769aa; border-color:#1769aa; font-weight:600; }"
        "QDialog#updateCheckDialog QPushButton#updateNowButton:disabled { color:#ffffff; background-color:@disabled; border-color:@disabled; }");
    style.replace(QStringLiteral("@window"), colors.color(QPalette::Window).name());
    style.replace(QStringLiteral("@text"), colors.color(QPalette::WindowText).name());
    style.replace(QStringLiteral("@base"), colors.color(QPalette::Base).name());
    style.replace(QStringLiteral("@card"), colors.color(QPalette::AlternateBase).name());
    style.replace(QStringLiteral("@button"), colors.color(QPalette::Button).name());
    style.replace(QStringLiteral("@accent"), colors.color(QPalette::Highlight).name());
    style.replace(QStringLiteral("@disabled"), colors.color(QPalette::Disabled, QPalette::Text).name());
    style.replace(QStringLiteral("@border"), dark ? QStringLiteral("#3a4a61") : QStringLiteral("#cbd6e2"));
    style.replace(QStringLiteral("@muted"), dark ? QStringLiteral("#b1bfd2") : QStringLiteral("#596a7e"));
    style.replace(QStringLiteral("@hover"), dark ? QStringLiteral("#33455f") : QStringLiteral("#edf4fc"));
    setStyleSheet(style);
    if (m_status && !m_status->text().isEmpty())
        setStatus(m_status->text(), m_statusIsError);
}

void UpdateCheckDialog::beginCheck() {
    if (m_preferences.manifestUrl.trimmed().isEmpty()) {
        setStatus(tr("尚未配置更新源，已跳过本次检查。"), true);
        m_versions->clear();
        skipStartupCheck();
        return;
    }
    const QUrl url(m_preferences.manifestUrl.trimmed());
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || url.isRelative() || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || !url.fragment().isEmpty() ||
        (scheme != QStringLiteral("https") &&
         !(m_preferences.allowInsecureHttp && scheme == QStringLiteral("http")))) {
        setStatus(tr("更新源地址无效或未允许 HTTP，已跳过本次检查。"), true);
        skipStartupCheck();
        return;
    }
    m_initialManifestUrl = url;
    setStatus(tr("正在连接更新源…"));
    m_timeout->start(m_preferences.timeoutSeconds * 1000);
#ifdef Q_OS_WIN
    if (scheme == QStringLiteral("https")) {
        checkWindowsHttps(url);
        return;
    }
#endif
    QNetworkRequest request(url);
    m_redirectCount = 0;
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("FOSD-Classic-QWidgets/%1").arg(m_currentVersion));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    m_reply = m_network->get(request);
    m_reply->setReadBufferSize(1024 * 1024 + 1);
}

#ifdef Q_OS_WIN
void UpdateCheckDialog::checkWindowsHttps(const QUrl &url) {
    const QString script = QCoreApplication::applicationDirPath() + QStringLiteral("/Updater/UpdateClient.ps1");
    if (!QFile::exists(script)) {
        m_timeout->stop();
        setStatus(tr("缺少 HTTPS 更新检查组件。请使用完整的发行包。"), true);
        skipStartupCheck();
        return;
    }
    auto *process = new QProcess(this);
    m_manifestProcess = process;
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || m_manifestProcess != process)
            return;
        m_manifestProcess = nullptr;
        m_timeout->stop();
        process->deleteLater();
        setStatus(tr("无法启动 Windows PowerShell 进行更新检查。"), true);
        skipStartupCheck();
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (m_manifestProcess != process)
            return;
        m_manifestProcess = nullptr;
        m_timeout->stop();
        if (status != QProcess::NormalExit || code != 0) {
            setStatus(tr("无法通过 HTTPS 读取更新清单。请检查网络连接和更新源地址。"), true);
            skipStartupCheck();
            return;
        }
        showManifest(QByteArray::fromBase64(process->readAllStandardOutput().trimmed()));
    });
    const QString powershell = QDir(qEnvironmentVariable("SystemRoot")).filePath(
        QStringLiteral("System32/WindowsPowerShell/v1.0/powershell.exe"));
    process->start(powershell, {
        QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"),
        QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
        QStringLiteral("-File"), script, QStringLiteral("-ReadManifest"),
        QStringLiteral("-ManifestUrl"), url.toString(QUrl::FullyEncoded)
    });
}
#endif

void UpdateCheckDialog::finishCheck(QNetworkReply *reply) {
    if (!reply || reply != m_reply)
        return;
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QVariant redirectAttribute = reply->attribute(QNetworkRequest::RedirectionTargetAttribute);
    if (statusCode >= 300 && statusCode < 400 && redirectAttribute.isValid()) {
        const QUrl targetUrl = reply->url().resolved(redirectAttribute.toUrl());
        reply->deleteLater();
        m_reply = nullptr;
        if (m_redirectCount >= 5 || !isAllowedUpdateRedirect(m_initialManifestUrl, targetUrl,
                                                              m_preferences.allowInsecureHttp)) {
            m_timeout->stop();
            setStatus(tr("更新源重定向地址不受支持，已跳过检查。"), true);
            skipStartupCheck();
            return;
        }
        ++m_redirectCount;
        QNetworkRequest request(targetUrl);
        request.setHeader(QNetworkRequest::UserAgentHeader,
                          QStringLiteral("FOSD-Classic-QWidgets/%1").arg(m_currentVersion));
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        m_reply = m_network->get(request);
        m_reply->setReadBufferSize(1024 * 1024 + 1);
        return;
    }
    m_timeout->stop();
    const QByteArray body = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString errorText = reply->errorString();
    reply->deleteLater();
    m_reply = nullptr;
    if (networkError != QNetworkReply::NoError || statusCode != 200) {
        setStatus(tr("更新检查失败：%1").arg(statusCode ? tr("HTTP %1").arg(statusCode) : errorText), true);
        skipStartupCheck();
        return;
    }
    showManifest(body);
}

void UpdateCheckDialog::showManifest(const QByteArray &body) {
    QString error;
    const QUrl &manifestUrl = m_initialManifestUrl;
    if (!parseUpdateManifest(body, manifestUrl, m_preferences.allowInsecureHttp,
                             QStringLiteral("FOSD-Classic-QWidgets"),
                             QStringLiteral("FOSD-Classic-QWidgets.exe"), &m_manifest, &error)) {
        setStatus(error, true);
        skipStartupCheck();
        return;
    }
    if (isGitHubReleaseUrl(manifestUrl) &&
        !isGitHubReleasePair(manifestUrl, m_manifest.packageUrl)) {
        setStatus(tr("GitHub 更新包必须位于当前仓库的 Release 附件路径。"), true);
        skipStartupCheck();
        return;
    }
    if (!isUpdateVersionNewer(m_manifest.version, m_currentVersion)) {
        setStatus(tr("当前已是最新版本。"));
        m_versions->setText(tr("当前版本：%1\n服务器版本：%2")
                                .arg(m_currentVersion, m_manifest.version));
        m_notes->clear();
        return;
    }
    setStatus(tr("发现可用更新。请选择立即更新或忽略本次更新。"));
    m_versions->setText(tr("当前版本：%1\n最新版本：%2")
                            .arg(m_currentVersion, m_manifest.version));
    m_notes->setPlainText(m_manifest.releaseNotes.isEmpty()
                              ? tr("发行方尚未提供本次更新说明。")
                              : m_manifest.releaseNotes);
    m_updateButton->setEnabled(true);
}

void UpdateCheckDialog::checkTimedOut() {
    if (m_manifestProcess) {
        auto *process = m_manifestProcess;
        m_manifestProcess = nullptr;
        process->kill();
    }
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    setStatus(tr("连接更新源超时，已跳过更新检查。"), true);
    skipStartupCheck();
}

bool UpdateCheckDialog::launchUpdater(QString *error) const {
    const QString sourceRoot = QCoreApplication::applicationDirPath() + QStringLiteral("/Updater");
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    const QString helperRoot = QDir(appData).filePath(QStringLiteral("Updater"));
    if (!QDir().mkpath(helperRoot)) {
        if (error) *error = tr("无法创建更新器目录：%1").arg(helperRoot);
        return false;
    }
    const QStringList helperFiles{QStringLiteral("UpdateClient.ps1"), QStringLiteral("Updater.Core.psm1")};
    for (const QString &name : helperFiles) {
        const QString source = QDir(sourceRoot).filePath(name);
        const QString destination = QDir(helperRoot).filePath(name);
        if (!QFile::exists(source)) {
            if (error) *error = tr("更新组件缺少文件：%1。请使用包含更新组件的发行包。\n路径：%2")
                                    .arg(name, source);
            return false;
        }
        if (QFile::exists(destination) && !QFile::remove(destination)) {
            if (error) *error = tr("无法更新本机更新组件：%1").arg(destination);
            return false;
        }
        if (!QFile::copy(source, destination)) {
            if (error) *error = tr("无法准备更新组件：%1").arg(name);
            return false;
        }
    }

    QStringList arguments{QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"),
                          QStringLiteral("Bypass"), QStringLiteral("-File"),
                          QDir(helperRoot).filePath(QStringLiteral("UpdateClient.ps1")),
                          QStringLiteral("-ManifestUrl"), m_preferences.manifestUrl.trimmed(),
                          QStringLiteral("-InstallDir"), QCoreApplication::applicationDirPath(),
                          QStringLiteral("-Product"), QStringLiteral("FOSD-Classic-QWidgets"),
                          QStringLiteral("-Executable"), QStringLiteral("FOSD-Classic-QWidgets.exe"),
                          QStringLiteral("-ExpectedVersion"), m_manifest.version,
                          QStringLiteral("-ExpectedSha256"), m_manifest.sha256,
                          QStringLiteral("-StartAfterUpdate")};
    if (m_preferences.allowInsecureHttp)
        arguments.append(QStringLiteral("-AllowInsecureHttp"));
    if (!QProcess::startDetached(QStringLiteral("powershell.exe"), arguments, helperRoot)) {
        if (error) *error = tr("无法启动 PowerShell 更新进程。请确认 Windows PowerShell 可用。");
        return false;
    }
    return true;
}

void UpdateCheckDialog::startUpdate() {
    QString error;
    if (!launchUpdater(&error)) {
        setStatus(error, true);
        return;
    }
    m_updateStarted = true;
    emit updateLaunched();
    accept();
}

void UpdateCheckDialog::setStatus(const QString &text, bool error) {
    m_statusIsError = error;
    m_status->setText(text);
    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    m_status->setStyleSheet(QStringLiteral("color: %1;").arg(
        error ? (dark ? QStringLiteral("#ff8f86") : QStringLiteral("#b42318"))
              : (dark ? QStringLiteral("#b1bfd2") : QStringLiteral("#596a7e"))));
}

void UpdateCheckDialog::skipStartupCheck() {
    if (m_startup)
        QTimer::singleShot(450, this, &QDialog::reject);
}

} // namespace classic
} // namespace ui
} // namespace fosd
