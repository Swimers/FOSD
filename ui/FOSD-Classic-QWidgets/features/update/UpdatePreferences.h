#pragma once

#include <QString>

namespace fosd {
namespace ui {
namespace classic {

inline QString defaultUpdateManifestUrl() {
    return QStringLiteral("https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json");
}

struct UpdatePreferences {
    QString manifestUrl = defaultUpdateManifestUrl();
    int timeoutSeconds = 8;
    bool checkOnStartup = true;
    bool allowInsecureHttp = false;
};

UpdatePreferences loadUpdatePreferences();
void saveUpdatePreferences(const UpdatePreferences &preferences);

} // namespace classic
} // namespace ui
} // namespace fosd
