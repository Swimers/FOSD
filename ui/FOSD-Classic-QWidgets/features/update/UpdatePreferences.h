#pragma once

#include <QString>

namespace fosd {
namespace ui {
namespace classic {

inline QString defaultUpdateManifestUrl() {
    return QStringLiteral("http://10.1.47.127:8765/manifest.json");
}

struct UpdatePreferences {
    QString manifestUrl = defaultUpdateManifestUrl();
    int timeoutSeconds = 4;
    bool checkOnStartup = true;
    bool allowInsecureHttp = true;
};

UpdatePreferences loadUpdatePreferences();
void saveUpdatePreferences(const UpdatePreferences &preferences);

} // namespace classic
} // namespace ui
} // namespace fosd
