#include "FOSD-Classic-QWidgets/features/update/UpdateManifest.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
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

QStringList githubReleaseParts(const QUrl &url) {
    if (!url.isValid() || url.isRelative() || (url.port(-1) != -1 && url.port(-1) != 443) || !url.userInfo().isEmpty() ||
        !url.fragment().isEmpty() || url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0 ||
        (url.host().compare(QStringLiteral("github.com"), Qt::CaseInsensitive) != 0 &&
         url.host().compare(QStringLiteral("www.github.com"), Qt::CaseInsensitive) != 0))
        return {};
    const QStringList parts = url.path().split(QStringLiteral("/"), QString::SkipEmptyParts);
    if (parts.size() != 6 || parts.at(2) != QStringLiteral("releases") ||
        !QRegularExpression(QStringLiteral("^[A-Za-z0-9_.-]+$")).match(parts.at(0)).hasMatch() ||
        !QRegularExpression(QStringLiteral("^[A-Za-z0-9_.-]+$")).match(parts.at(1)).hasMatch() ||
        parts.at(5).isEmpty())
        return {};
    const bool latest = parts.at(3) == QStringLiteral("latest") && parts.at(4) == QStringLiteral("download");
    const bool versioned = parts.at(3) == QStringLiteral("download") && !parts.at(4).isEmpty();
    return latest || versioned ? parts : QStringList{};
}

bool isGitHubAssetHost(const QString &host) {
    return host.compare(QStringLiteral("release-assets.githubusercontent.com"), Qt::CaseInsensitive) == 0 ||
           host.compare(QStringLiteral("objects.githubusercontent.com"), Qt::CaseInsensitive) == 0 ||
           host.compare(QStringLiteral("github-releases.githubusercontent.com"), Qt::CaseInsensitive) == 0;
}
} // namespace

bool isGitHubReleaseUrl(const QUrl &url) {
    return !githubReleaseParts(url).isEmpty();
}

bool isGitHubReleasePair(const QUrl &manifestUrl, const QUrl &packageUrl) {
    const QStringList manifestParts = githubReleaseParts(manifestUrl);
    const QStringList packageParts = githubReleaseParts(packageUrl);
    return !manifestParts.isEmpty() && !packageParts.isEmpty() &&
           manifestParts.at(0).compare(packageParts.at(0), Qt::CaseInsensitive) == 0 &&
           manifestParts.at(1).compare(packageParts.at(1), Qt::CaseInsensitive) == 0;
}

bool isAllowedUpdateRedirect(const QUrl &initialUrl, const QUrl &targetUrl,
                             bool allowInsecureHttp) {
    if (!targetUrl.isValid() || targetUrl.isRelative() || !targetUrl.host().size() ||
        (targetUrl.port(-1) != -1 && targetUrl.port(-1) != 443) ||
        !targetUrl.userInfo().isEmpty() || !targetUrl.fragment().isEmpty())
        return false;
    if (targetUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0 &&
        !(allowInsecureHttp && targetUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0 &&
          initialUrl.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0))
        return false;
    if (!isGitHubReleaseUrl(initialUrl))
        return false;
    const bool githubHost = targetUrl.host().compare(QStringLiteral("github.com"), Qt::CaseInsensitive) == 0 ||
                            targetUrl.host().compare(QStringLiteral("www.github.com"), Qt::CaseInsensitive) == 0;
    if (githubHost) {
        if (!isGitHubReleasePair(initialUrl, targetUrl))
            return false;
        const QString initialPath = initialUrl.path().chopped(initialUrl.path().endsWith('/') ? 1 : 0);
        const QString targetPath = targetUrl.path().chopped(targetUrl.path().endsWith('/') ? 1 : 0);
        if (initialPath.compare(targetPath, Qt::CaseInsensitive) == 0)
            return true;
        const QStringList initialParts = githubReleaseParts(initialUrl);
        const QStringList targetParts = githubReleaseParts(targetUrl);
        return initialParts.at(3) == QStringLiteral("latest") &&
               targetParts.at(3) == QStringLiteral("download") &&
               initialParts.at(5).compare(targetParts.at(5), Qt::CaseInsensitive) == 0;
    }
    return targetUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 &&
           isGitHubAssetHost(targetUrl.host());
}

bool isCompatiblePackageUrl(const QUrl &manifestUrl, const QUrl &packageUrl,
                            bool allowInsecureHttp) {
    if (!safeUpdateUrl(packageUrl, allowInsecureHttp))
        return false;
    if (isGitHubReleaseUrl(manifestUrl))
        return isGitHubReleasePair(manifestUrl, packageUrl);
    const QUrl manifestAuthority = manifestUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment |
                                                        QUrl::RemoveQuery);
    const QUrl packageAuthority = packageUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveFragment |
                                                       QUrl::RemoveQuery);
    if (manifestAuthority.scheme().compare(packageAuthority.scheme(), Qt::CaseInsensitive) == 0 &&
        manifestAuthority.authority().compare(packageAuthority.authority(), Qt::CaseInsensitive) == 0)
        return true;
    return isGitHubReleasePair(manifestUrl, packageUrl);
}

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
    if (!isCompatiblePackageUrl(manifestUrl, packageUrl, allowInsecureHttp)) {
        return fail(error, QStringLiteral("安装包必须来自同一更新源，或同一 GitHub 仓库的 Release。"));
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
