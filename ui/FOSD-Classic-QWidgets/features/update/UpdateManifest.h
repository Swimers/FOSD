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

bool parseUpdateManifest(const QByteArray &json, const QUrl &manifestUrl,
                         bool allowInsecureHttp, const QString &expectedProduct,
                         const QString &expectedExecutable, UpdateManifest *manifest,
                         QString *error = nullptr);
bool isUpdateVersionNewer(const QString &candidate, const QString &current);

} // namespace classic
} // namespace ui
} // namespace fosd
