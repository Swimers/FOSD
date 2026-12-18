#pragma once

#include <QString>
#include <QUrl>

namespace fosd {
namespace ui {
namespace classic {

struct UpdateManifest {
    QString product;
    QString version;
    QUrl packageUrl;
    QString sha256;
    QString executable;
    QString releaseNotes;
};

bool isGitHubReleaseUrl(const QUrl &url);
bool isGitHubUpdateManifestUrl(const QUrl &url);
bool isGitHubReleasePair(const QUrl &manifestUrl, const QUrl &packageUrl);
bool isAllowedUpdateRedirect(const QUrl &initialUrl, const QUrl &targetUrl);

bool parseUpdateManifest(const QByteArray &json, const QUrl &manifestUrl,
                         const QString &expectedProduct,
                         const QString &expectedExecutable, UpdateManifest *manifest,
                         QString *error = nullptr);
bool isUpdateVersionNewer(const QString &candidate, const QString &current);

} // namespace classic
} // namespace ui
} // namespace fosd
