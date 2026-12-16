#include "FOSD-Classic-QWidgets/features/update/UpdateManifest.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>

namespace fosd {
namespace ui {
namespace classic {
namespace {
bool fail(QString *error, const QString &message) {
    if (error)
        *error = message;
    return false;
}

bool safeUpdateUrl(const QUrl &url, bool allowInsecureHttp) {
    const QString scheme = url.scheme().toLower();
    return url.isValid() && !url.isRelative() && !url.host().isEmpty() &&
           url.userInfo().isEmpty() && url.fragment().isEmpty() &&
           (scheme == QStringLiteral("https") ||
            (allowInsecureHttp && scheme == QStringLiteral("http")));
}
} // namespace

bool parseUpdateManifest(const QByteArray &json, const QUrl &manifestUrl,
                         bool allowInsecureHttp, const QString &expectedProduct,
                         const QString &expectedExecutable, UpdateManifest *manifest,
                         QString *error) {
    if (!manifest)
        return fail(error, QStringLiteral("更新清单接收对象无效。"));
    if (json.size() > 1024 * 1024)
        return fail(error, QStringLiteral("更新清单超过 1 MiB 限制。"));
    if (!safeUpdateUrl(manifestUrl, allowInsecureHttp))
        return fail(error, QStringLiteral("更新清单地址必须使用 HTTPS。"));

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(error, QStringLiteral("更新清单格式错误：%1").arg(parseError.errorString()));
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("schemaVersion")).toInt(-1) != 1 ||
        object.value(QStringLiteral("product")).toString() != expectedProduct ||
        object.value(QStringLiteral("executable")).toString().compare(
            expectedExecutable, Qt::CaseInsensitive) != 0) {
        return fail(error, QStringLiteral("更新清单与当前产品不匹配。"));
    }

    const QString version = object.value(QStringLiteral("version")).toString();
    static const QRegularExpression versionPattern(
        QStringLiteral("^\\d+\\.\\d+\\.\\d+(?:[-+][A-Za-z0-9.-]+)?$"));
    const QString packagePath = object.value(QStringLiteral("packageUrl")).toString();
    const QString hash = object.value(QStringLiteral("sha256")).toString();
    if (!versionPattern.match(version).hasMatch() || packagePath.isEmpty() ||
        !QRegularExpression(QStringLiteral("^[A-Fa-f0-9]{64}$")).match(hash).hasMatch()) {
        return fail(error, QString::fromUtf8(QByteArray::fromHex("e69bb4e696b0e6b885e58d95e79a84e78988e69cace38081e5ae89e8a385e58c85e59cb0e59d80e68896205348412d32353620e697a0e69588e38082")));
    }

    const QUrl packageUrl = manifestUrl.resolved(QUrl(packagePath));
    if (!safeUpdateUrl(packageUrl, allowInsecureHttp) ||
        packageUrl.scheme().compare(manifestUrl.scheme(), Qt::CaseInsensitive) != 0 ||
        packageUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment |
                            QUrl::RemoveQuery).authority().compare(
            manifestUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment |
                                 QUrl::RemoveQuery).authority(), Qt::CaseInsensitive) != 0) {
        return fail(error, QStringLiteral("安装包必须来自更新清单所在的同一主机。"));
    }

    manifest->product = expectedProduct;
    manifest->version = version;
    manifest->packageUrl = packageUrl;
    manifest->sha256 = hash.toLower();
    manifest->executable = expectedExecutable;
    manifest->releaseNotes = object.value(QStringLiteral("releaseNotes")).toString().left(8000);
    if (error)
        error->clear();
    return true;
}

bool isUpdateVersionNewer(const QString &candidate, const QString &current) {
    const QVersionNumber candidateVersion = QVersionNumber::fromString(candidate);
    const QVersionNumber currentVersion = QVersionNumber::fromString(current);
    return !candidateVersion.isNull() && !currentVersion.isNull() &&
           QVersionNumber::compare(candidateVersion, currentVersion) > 0;
}

} // namespace classic
} // namespace ui
} // namespace fosd
