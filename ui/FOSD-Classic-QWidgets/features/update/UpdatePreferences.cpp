#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"
#include "FOSD-Classic-QWidgets/features/update/UpdateManifest.h"

#include <QSettings>

namespace fosd {
namespace ui {
namespace classic {
namespace {
bool isLegacyDefaultUrl(const QString &value) {
    return value.compare(QStringLiteral("https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json"),
                         Qt::CaseInsensitive) == 0;
}
} // namespace

UpdatePreferences loadUpdatePreferences() {
    QSettings settings;
    UpdatePreferences result;
    result.manifestUrl = settings.value(QStringLiteral("updater/manifestUrl"),
                                        defaultUpdateManifestUrl()).toString().trimmed();
    if (!isGitHubUpdateManifestUrl(QUrl(result.manifestUrl)) || isLegacyDefaultUrl(result.manifestUrl)) {
        result.manifestUrl = defaultUpdateManifestUrl();
        if (settings.contains(QStringLiteral("updater/manifestUrl")))
            settings.setValue(QStringLiteral("updater/manifestUrl"), result.manifestUrl);
    }
    result.timeoutSeconds = qBound(1, settings.value(QStringLiteral("updater/timeoutSeconds"), 8).toInt(), 30);
    result.checkOnStartup = settings.value(QStringLiteral("updater/checkOnStartup"), true).toBool();
    settings.remove(QStringLiteral("updater/allowInsecureHttp"));
    return result;
}

void saveUpdatePreferences(const UpdatePreferences &preferences) {
    QSettings settings;
    settings.setValue(QStringLiteral("updater/manifestUrl"), preferences.manifestUrl.trimmed());
    settings.setValue(QStringLiteral("updater/timeoutSeconds"), qBound(1, preferences.timeoutSeconds, 30));
    settings.setValue(QStringLiteral("updater/checkOnStartup"), preferences.checkOnStartup);
    settings.sync();
}

} // namespace classic
} // namespace ui
} // namespace fosd
