#include "FOSD-Classic-QWidgets/features/update/SoftwareSettingsDialog.h"
#include "FOSD-Classic-QWidgets/features/update/UpdateManifest.h"
#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"
#include "FOSD-Classic-QWidgets/features/update/UpdateCheckDialog.h"
#include "FOSD-Classic-QWidgets/application/WorkbenchView.h"
#include "logging/LoggingControl.h"
#include "config/ParameterStore.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QColor>
#include <QDir>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTcpSocket>
#include <QStyle>
#include <QStyleOptionSpinBox>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QComboBox>
#include <QtCore5Compat/QTextCodec>
#include <QtTest>

using namespace fosd::ui::classic;

class UpdateFeaturesTests final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("FOSD-Test"));
        QCoreApplication::setApplicationName(QStringLiteral("Updater-Tests"));
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QVERIFY(m_settingsDirectory.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
    }

    void manifestValidatesProductOriginAndReleaseNotes() {
        UpdateManifest manifest;
        QString error;
        const QByteArray json = R"({
            "schemaVersion":1,"product":"FOSD-Classic-QWidgets","version":"3.1.0",
            "packageUrl":"packages/release.zip","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
            "executable":"FOSD-Classic-QWidgets.exe","releaseNotes":"\u4fee\u590d\u91c7\u96c6\u7a33\u5b9a\u6027"
        })";
        QVERIFY2(parseUpdateManifest(json, QUrl(QStringLiteral("https://updates.example.com/manifest.json")),
                                     false, QStringLiteral("FOSD-Classic-QWidgets"),
                                     QStringLiteral("FOSD-Classic-QWidgets.exe"), &manifest, &error),
                 qPrintable(error));
        QCOMPARE(manifest.version, QStringLiteral("3.1.0"));
        QCOMPARE(manifest.packageUrl.host(), QStringLiteral("updates.example.com"));
        QCOMPARE(manifest.releaseNotes,
                 QString::fromUtf8(QByteArray::fromHex("e4bfaee5a48de98787e99b86e7a8b3e5ae9ae680a7")));
        QCOMPARE(manifest.sha256, QStringLiteral("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"));
    }

    void manifestRejectsInsecureAndCrossOriginPackages() {
        const QByteArray httpsJson = R"({"schemaVersion":1,"product":"FOSD-Classic-QWidgets","version":"3.1.0","packageUrl":"http://updates.example.com/packages/a.zip","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","executable":"FOSD-Classic-QWidgets.exe"})";
        UpdateManifest manifest;
        QString error;
        QVERIFY(!parseUpdateManifest(httpsJson, QUrl(QStringLiteral("https://updates.example.com/manifest.json")),
                                     true, QStringLiteral("FOSD-Classic-QWidgets"),
                                     QStringLiteral("FOSD-Classic-QWidgets.exe"), &manifest, &error));
        QVERIFY(!error.isEmpty());
        const QByteArray crossOrigin = R"({"schemaVersion":1,"product":"FOSD-Classic-QWidgets","version":"3.1.0","packageUrl":"https://other.example.com/a.zip","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","executable":"FOSD-Classic-QWidgets.exe"})";
        QVERIFY(!parseUpdateManifest(crossOrigin, QUrl(QStringLiteral("https://updates.example.com/manifest.json")),
                                     false, QStringLiteral("FOSD-Classic-QWidgets"),
                                     QStringLiteral("FOSD-Classic-QWidgets.exe"), &manifest, &error));
        const QByteArray insecure = R"({"schemaVersion":1,"product":"FOSD-Classic-QWidgets","version":"3.1.0","packageUrl":"packages/a.zip","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","executable":"FOSD-Classic-QWidgets.exe"})";
        QVERIFY(!parseUpdateManifest(insecure, QUrl(QStringLiteral("http://updates.example.com/manifest.json")),
                                     false, QStringLiteral("FOSD-Classic-QWidgets"),
                                     QStringLiteral("FOSD-Classic-QWidgets.exe"), &manifest, &error));
    }

    void githubReleaseManifestAndPackageMustShareRepository() {
        const QByteArray githubManifest = R"({"schemaVersion":1,"product":"FOSD-Classic-QWidgets","version":"3.1.0","packageUrl":"https://github.com/Swimers/FOSD/releases/download/V3.1.0/FOSD-Classic-QWidgets-3.1.0-win64.zip","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","executable":"FOSD-Classic-QWidgets.exe"})";
        const QUrl manifestUrl(QStringLiteral("https://github.com/Swimers/FOSD/releases/latest/download/manifest.json"));
        UpdateManifest manifest;
        QString error;
        QVERIFY(isGitHubReleaseUrl(manifestUrl));
        QVERIFY2(parseUpdateManifest(githubManifest, manifestUrl, false,
                                     QStringLiteral("FOSD-Classic-QWidgets"),
                                     QStringLiteral("FOSD-Classic-QWidgets.exe"), &manifest, &error),
                 qPrintable(error));
        QVERIFY(isGitHubReleasePair(manifestUrl, manifest.packageUrl));

        const QUrl otherRepository(QStringLiteral("https://github.com/Other/FOSD/releases/download/V3.1.0/package.zip"));
        const QUrl assetHost(QStringLiteral("https://release-assets.githubusercontent.com/signed/path?token=abc"));
        const QUrl unknownHost(QStringLiteral("https://downloads.example.com/package.zip"));
        const QUrl insecure(QStringLiteral("http://release-assets.githubusercontent.com/package.zip"));
        const QUrl wrongRelease(QStringLiteral("https://github.com/Swimers/FOSD/releases/download/v3.1.1/other.zip"));
        const QUrl unusualPort(QStringLiteral("https://release-assets.githubusercontent.com:444/package.zip"));
        QVERIFY(!isGitHubReleasePair(manifestUrl, otherRepository));
        QVERIFY(isAllowedUpdateRedirect(manifestUrl, assetHost, false));
        QVERIFY(isAllowedUpdateRedirect(manifestUrl, QUrl(QStringLiteral("https://github.com/Swimers/FOSD/releases/download/V3.1.0/manifest.json")), false));
        QVERIFY(!isAllowedUpdateRedirect(manifest.packageUrl, wrongRelease, false));
        QVERIFY(!isAllowedUpdateRedirect(manifestUrl, unknownHost, false));
        QVERIFY(!isAllowedUpdateRedirect(manifestUrl, insecure, true));
        QVERIFY(!isAllowedUpdateRedirect(manifestUrl, unusualPort, false));
        QVERIFY(!isAllowedUpdateRedirect(QUrl(QStringLiteral("https://updates.example.com/manifest.json")),
                                         assetHost, false));
    }

    void updatePreferencesDefaultToConfiguredHost() {
        QSettings settings;
        settings.clear();
        settings.sync();

        const UpdatePreferences preferences = loadUpdatePreferences();
        QCOMPARE(preferences.manifestUrl, defaultUpdateManifestUrl());
        QCOMPARE(preferences.manifestUrl,
                 QStringLiteral("https://github.com/Swimers/FOSD/releases/latest/download/manifest.json"));
        QVERIFY(preferences.checkOnStartup);
        QVERIFY(!preferences.allowInsecureHttp);
        settings.setValue("updater/manifestUrl",
                          "https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json");
        QCOMPARE(loadUpdatePreferences().manifestUrl, defaultUpdateManifestUrl());
        settings.remove("updater/manifestUrl");
    }

    void versionsAndSettingsRoundTrip() {
        QVERIFY(isUpdateVersionNewer(QStringLiteral("3.1.0"), QStringLiteral("3.0.9")));
        QVERIFY(!isUpdateVersionNewer(QStringLiteral("3.0.0"), QStringLiteral("3.0.0")));
        QVERIFY(!isUpdateVersionNewer(QStringLiteral("3.0.0"), QStringLiteral("3.1.0")));
        UpdatePreferences expected;
        expected.manifestUrl = QStringLiteral("https://updates.example.com/manifest.json");
        expected.timeoutSeconds = 9;
        expected.checkOnStartup = false;
        expected.allowInsecureHttp = true;
        saveUpdatePreferences(expected);
        const UpdatePreferences actual = loadUpdatePreferences();
        QCOMPARE(actual.manifestUrl, expected.manifestUrl);
        QCOMPARE(actual.timeoutSeconds, expected.timeoutSeconds);
        QCOMPARE(actual.checkOnStartup, expected.checkOnStartup);
        QCOMPARE(actual.allowInsecureHttp, expected.allowInsecureHttp);
    }

    void legacyDefaultAddressIsRepairedWithoutChangingCustomHosts() {
        QSettings settings;
        const QByteArray oldUrlUtf8 = "http://\xe5\x8f\x91\xe5\xb8\x83\xe4\xb8\xbb\xe6\x9c\xba"
                                      "IP:8765/manifest.json";
        settings.setValue(QStringLiteral("updater/manifestUrl"), QString::fromUtf8(oldUrlUtf8));
        settings.sync();
        QCOMPARE(loadUpdatePreferences().manifestUrl, defaultUpdateManifestUrl());
        for (const char *name : {"GBK", "GB18030", "Windows-1252"}) {
            auto *codec = QTextCodec::codecForName(name);
            QVERIFY(codec);
            settings.setValue(QStringLiteral("updater/manifestUrl"),
                              codec->toUnicode(oldUrlUtf8));
            settings.sync();
            QCOMPARE(loadUpdatePreferences().manifestUrl, defaultUpdateManifestUrl());
            QCOMPARE(settings.value(QStringLiteral("updater/manifestUrl")).toString(),
                     defaultUpdateManifestUrl());
        }
        settings.setValue(QStringLiteral("updater/manifestUrl"),
                          QStringLiteral("http://10.1.47.127:8765/manifest.json"));
        settings.sync();
        QCOMPARE(loadUpdatePreferences().manifestUrl, defaultUpdateManifestUrl());
        const QString custom = QStringLiteral("http://192.168.1.80:8765/manifest.json");
        settings.setValue(QStringLiteral("updater/manifestUrl"), custom);
        settings.sync();
        QCOMPARE(loadUpdatePreferences().manifestUrl, custom);
    }

    void settingsWindowHasExpandableNavigationAndUpdateControls() {
        SoftwareSettingsDialog dialog;
        dialog.show();
        QCoreApplication::processEvents();
        QVERIFY(dialog.findChild<QLineEdit *>(QStringLiteral("updateManifestUrl")));
        QVERIFY(dialog.findChild<QSpinBox *>(QStringLiteral("updateTimeoutSeconds")));
        QVERIFY(dialog.findChild<QCheckBox *>(QStringLiteral("checkUpdatesOnStartup")));
        QVERIFY(dialog.findChild<QCheckBox *>(QStringLiteral("allowInsecureUpdateHttp")));
        QVERIFY(dialog.findChild<QPushButton *>(QStringLiteral("checkUpdatesNowButton")));
        QCOMPARE(dialog.findChild<QListWidget *>(QStringLiteral("settingsNavigation"))->count(), 4);
        auto *pages = dialog.findChild<QStackedWidget *>(QStringLiteral("settingsPages"));
        QVERIFY(pages);
        QVERIFY(pages->width() > 500);
        QVERIFY(pages->height() > 350);
        auto *save = dialog.findChild<QPushButton *>(QStringLiteral("saveSettingsButton"));
        QVERIFY(save);
        QVERIFY(save->isVisible());
        QVERIFY(!save->text().isEmpty());
    }

    void settingsWindowFollowsWorkbenchTheme_data() {
        QTest::addColumn<bool>("dark");
        QTest::newRow("dark") << true;
        QTest::newRow("light") << false;
    }

    void settingsWindowFollowsWorkbenchTheme() {
        QFETCH(bool, dark);
        WorkbenchView host;
        host.applyTheme(dark);
        SoftwareSettingsDialog dialog(&host);
        dialog.show();
        QCoreApplication::processEvents();

        auto *content = dialog.findChild<QWidget *>(QStringLiteral("settingsContent"));
        QVERIFY(content);
        const QColor contentCorner = content->grab().toImage().pixelColor(content->width() - 4, 4);
        QCOMPARE(contentCorner, host.palette().color(QPalette::Window));

        auto *navigation = dialog.findChild<QListWidget *>(QStringLiteral("settingsNavigation"));
        QVERIFY(navigation);
        navigation->setCurrentRow(1);
        QCoreApplication::processEvents();

        const auto contrastRatio = [](const QColor &foreground, const QColor &background) {
            const auto luminance = [](const QColor &color) {
                const auto linear = [](double channel) {
                    channel /= 255.0;
                    return channel <= 0.04045 ? channel / 12.92
                                               : qPow((channel + 0.055) / 1.055, 2.4);
                };
                return 0.2126 * linear(color.red()) + 0.7152 * linear(color.green()) +
                       0.0722 * linear(color.blue());
            };
            const double first = luminance(foreground);
            const double second = luminance(background);
            return (qMax(first, second) + 0.05) / (qMin(first, second) + 0.05);
        };

        auto *manifestField = dialog.findChild<QLineEdit *>(QStringLiteral("updateManifestUrl"));
        QVERIFY(manifestField);
        QLabel *manifestLabel = nullptr;
        for (QLabel *label : dialog.findChildren<QLabel *>()) {
            if (label->buddy() == manifestField) {
                manifestLabel = label;
                break;
            }
        }
        QVERIFY(manifestLabel);
        const QColor cardColor = host.property("fosdThemePalette").value<QPalette>().color(QPalette::AlternateBase);
        QVERIFY2(contrastRatio(manifestLabel->palette().color(QPalette::WindowText), cardColor) >= 4.5,
                 qPrintable(QStringLiteral("label=%1 card=%2 hostText=%3").arg(
                     manifestLabel->palette().color(QPalette::WindowText).name(), cardColor.name(),
                     host.palette().color(QPalette::WindowText).name())));

        auto *autoCheck = dialog.findChild<QCheckBox *>(QStringLiteral("checkUpdatesOnStartup"));
        QVERIFY(autoCheck);
        QVERIFY(contrastRatio(autoCheck->palette().color(QPalette::WindowText), cardColor) >= 4.5);
        for (QLabel *label : dialog.findChildren<QLabel *>()) {
            if (label->property("settingsRole").toString().contains(QStringLiteral("Hint"), Qt::CaseInsensitive))
                QVERIFY(contrastRatio(label->palette().color(QPalette::WindowText), cardColor) >= 4.5);
        }

        auto *save = dialog.findChild<QPushButton *>(QStringLiteral("saveSettingsButton"));
        QVERIFY(save);
        const QImage renderedSave = save->grab().toImage();
        QVERIFY(!renderedSave.isNull());
        QVERIFY2(renderedSave.pixelColor(renderedSave.width() - 12, renderedSave.height() / 2) ==
                     QColor(QStringLiteral("#1769aa")),
                 qPrintable(renderedSave.pixelColor(renderedSave.width() - 12,
                                                    renderedSave.height() / 2).name()));
        int whiteGlyphPixels = 0;
        for (int y = 4; y < renderedSave.height() - 4; ++y) {
            for (int x = 8; x < renderedSave.width() - 8; ++x) {
                const QColor pixel = renderedSave.pixelColor(x, y);
                if (pixel.red() > 230 && pixel.green() > 230 && pixel.blue() > 230)
                    ++whiteGlyphPixels;
            }
        }
        QVERIFY(whiteGlyphPixels > 0);

        auto *timeout = dialog.findChild<QSpinBox *>(QStringLiteral("updateTimeoutSeconds"));
        QVERIFY(timeout);
        QStyleOptionSpinBox option;
        option.initFrom(timeout);
        option.buttonSymbols = timeout->buttonSymbols();
        option.stepEnabled = QAbstractSpinBox::StepUpEnabled | QAbstractSpinBox::StepDownEnabled;
        const QRect up = timeout->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxUp, timeout);
        const QRect down = timeout->style()->subControlRect(QStyle::CC_SpinBox, &option, QStyle::SC_SpinBoxDown, timeout);
        QVERIFY(up.width() >= 24 && up.height() >= 18);
        QVERIFY(down.width() >= 24 && down.height() >= 18);
        timeout->setValue(4);
        QTest::mouseClick(timeout, Qt::LeftButton, Qt::NoModifier, up.center());
        QCOMPARE(timeout->value(), 5);
        QTest::mouseClick(timeout, Qt::LeftButton, Qt::NoModifier, down.center());
        QCOMPARE(timeout->value(), 4);
        timeout->setValue(timeout->maximum());
        QTest::mouseClick(timeout, Qt::LeftButton, Qt::NoModifier, up.center());
        QCOMPARE(timeout->value(), timeout->maximum());
        timeout->setValue(timeout->minimum());
        QTest::mouseClick(timeout, Qt::LeftButton, Qt::NoModifier, down.center());
        QCOMPARE(timeout->value(), timeout->minimum());
        timeout->setValue(4);

        const QString screenshotDir = qEnvironmentVariable("FOSD_UI_SCREENSHOT_DIR");
        if (!screenshotDir.isEmpty()) {
            QVERIFY(QDir().mkpath(screenshotDir));
            QVERIFY(dialog.grab().save(QDir(screenshotDir).filePath(dark ? "settings-dark.png" : "settings-light.png")));
        }

        // A settings window that is already open must refresh as well.
        host.applyTheme(!dark);
        QTRY_COMPARE(content->grab().toImage().pixelColor(content->width() - 4, 4),
                     host.palette().color(QPalette::Window));
        QVERIFY2(contrastRatio(manifestLabel->palette().color(QPalette::WindowText),
                               host.property("fosdThemePalette").value<QPalette>().color(QPalette::AlternateBase)) >= 4.5,
                 qPrintable(QStringLiteral("switched label=%1 card=%2 hostText=%3").arg(
                     manifestLabel->palette().color(QPalette::WindowText).name(),
                     host.property("fosdThemePalette").value<QPalette>().color(QPalette::AlternateBase).name(),
                     host.palette().color(QPalette::WindowText).name())));
    }

    void startupCheckTimeoutClosesAndSkipsUpdate() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        UpdatePreferences preferences;
        preferences.manifestUrl = QStringLiteral("http://127.0.0.1:%1/manifest.json")
                                      .arg(server.serverPort());
        preferences.timeoutSeconds = 1;
        preferences.allowInsecureHttp = true;
        UpdateCheckDialog dialog(preferences, QStringLiteral("3.0.0"), true);
        QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("configureUpdateSourceButton")));
        QCOMPARE(dialog.exec(), int(QDialog::Rejected));
        QVERIFY(dialog.findChild<QLabel *>(QStringLiteral("updateDialogStatus"))
                    ->text().contains(QString::fromUtf8("已跳过更新检查")));
    }

    void updateDialogShowsReadableManifestErrorAndTracksTheme_data() {
        QTest::addColumn<bool>("dark");
        QTest::newRow("dark") << true;
        QTest::newRow("light") << false;
    }

    void updateDialogShowsReadableManifestErrorAndTracksTheme() {
        QFETCH(bool, dark);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        const QByteArray manifest = R"({"schemaVersion":1,"product":"FOSD-Classic-QWidgets","version":"3.0.1","packageUrl":"release.zip","sha256":"REPLACE_WITH_64_HEX_SHA256_CHARACTERS","executable":"FOSD-Classic-QWidgets.exe"})";
        connect(&server, &QTcpServer::newConnection, &server, [this, &server, manifest] {
            QTcpSocket *socket = server.nextPendingConnection();
            if (!socket)
                return;
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, manifest] {
                socket->readAll();
                const QByteArray response = "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                    QByteArray::number(manifest.size()) + "\r\nConnection: close\r\n\r\n" + manifest;
                socket->write(response);
                socket->disconnectFromHost();
            });
        });

        WorkbenchView host;
        host.applyTheme(dark);
        UpdatePreferences preferences;
        preferences.manifestUrl = QStringLiteral("http://127.0.0.1:%1/manifest.json").arg(server.serverPort());
        preferences.timeoutSeconds = 2;
        preferences.allowInsecureHttp = true;
        UpdateCheckDialog dialog(preferences, QStringLiteral("3.0.0"), false, &host);
        dialog.show();

        auto *status = dialog.findChild<QLabel *>(QStringLiteral("updateDialogStatus"));
        QVERIFY(status);
        const QString expected = QString::fromUtf8(QByteArray::fromHex(
            "e69bb4e696b0e6b885e58d95e79a84e78988e69cace38081e5ae89e8a385e58c85e59cb0e59d80e68896"
            "205348412d32353620e697a0e69588e38082"));
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), expected, 3000);
        QVERIFY(status->styleSheet().contains(dark ? QStringLiteral("#ff8f86") : QStringLiteral("#b42318")));

        host.applyTheme(!dark);
        const QString switchedErrorColor = !dark ? QStringLiteral("#ff8f86") : QStringLiteral("#b42318");
        QTRY_VERIFY(status->styleSheet().contains(switchedErrorColor));
        QCOMPARE(dialog.palette().color(QPalette::Window),
                 host.property("fosdThemePalette").value<QPalette>().color(QPalette::Window));
    }

    void workbenchHasSoftwareSettingsEntry() {
        WorkbenchView view;
        QVERIFY(view.findChild<QPushButton *>(QStringLiteral("pbtn_Settings")));
    }

    void softwareSettingsLoggingPage() {
        SoftwareSettingsDialog dialog;
        auto *enabled = dialog.findChild<QCheckBox *>(QStringLiteral("loggingEnabledCheck"));
        auto *level = dialog.findChild<QComboBox *>(QStringLiteral("loggingLevelCombo"));
        auto *retention = dialog.findChild<QSpinBox *>(QStringLiteral("loggingRetentionSpin"));
        auto *dump = dialog.findChild<QCheckBox *>(QStringLiteral("loggingCrashDumpCheck"));
        QVERIFY(enabled); QVERIFY(level); QVERIFY(retention); QVERIFY(dump);
        level->setCurrentIndex(2); retention->setValue(30); enabled->setChecked(true);
        auto *save = dialog.findChild<QPushButton *>(QStringLiteral("saveSettingsButton"));
        QVERIFY(save); QTest::mouseClick(save, Qt::LeftButton);
    }

private:
    QTemporaryDir m_settingsDirectory;
};

QTEST_MAIN(UpdateFeaturesTests)
#include "update_features_tests.moc"
