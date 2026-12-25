#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"

#include <QSettings>
#include <QtCore5Compat/QTextCodec>

namespace fosd {
namespace ui {
namespace classic {
namespace {
bool isLegacyDefaultUrl(const QString &value) {
    if (value == QStringLiteral("https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json"))
        return true;
    // Migrate the old placeholder default, including strings corrupted by
    // older MSVC builds that decoded its UTF-8 bytes using a local code page.
    // User-configured hostnames and addresses are left untouched.
    const QByteArray utf8 = "http://\xe5\x8f\x91\xe5\xb8\x83\xe4\xb8\xbb\xe6\x9c\xba"
                            "IP:8765/manifest.json";
    if (value == QString::fromUtf8(utf8))
        return true;
    if (value.compare(QStringLiteral("http://10.1.47.127:8765/manifest.json"), Qt::CaseInsensitive) == 0 ||
        value.compare(QStringLiteral("http://发布主机IP:8765/manifest.json"), Qt::CaseInsensitive) == 0)
        return true;
    for (const char *name : {"GBK", "GB18030", "Windows-1252"}) {
        if (QTextCodec *codec = QTextCodec::codecForName(name)) {
            if (value == codec->toUnicode(utf8))
                return true;
        }
    }
    return false;
}
} // namespace

UpdatePreferences loadUpdatePreferences() {
    QSettings settings;
    UpdatePreferences result;
    result.manifestUrl = settings.value(QStringLiteral("updater/manifestUrl"),
                                        defaultUpdateManifestUrl()).toString().trimmed();
    if (result.manifestUrl.isEmpty() || isLegacyDefaultUrl(result.manifestUrl)) {
        result.manifestUrl = defaultUpdateManifestUrl();
        if (settings.contains(QStringLiteral("updater/manifestUrl")))
            settings.setValue(QStringLiteral("updater/manifestUrl"), result.manifestUrl);
    }
    result.timeoutSeconds = qBound(1, settings.value(QStringLiteral("updater/timeoutSeconds"), 8).toInt(), 30);
    result.checkOnStartup = settings.value(QStringLiteral("updater/checkOnStartup"), true).toBool();
    result.allowInsecureHttp = settings.value(QStringLiteral("updater/allowInsecureHttp"), false).toBool();
    return result;
}

void saveUpdatePreferences(const UpdatePreferences &preferences) {
    QSettings settings;
    settings.setValue(QStringLiteral("updater/manifestUrl"), preferences.manifestUrl.trimmed());
    settings.setValue(QStringLiteral("updater/timeoutSeconds"), qBound(1, preferences.timeoutSeconds, 30));
    settings.setValue(QStringLiteral("updater/checkOnStartup"), preferences.checkOnStartup);
    settings.setValue(QStringLiteral("updater/allowInsecureHttp"), preferences.allowInsecureHttp);
    settings.sync();
}

} // namespace classic
} // namespace ui
} // namespace fosd
