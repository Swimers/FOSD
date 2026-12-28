#include "SystemInfoCollector.h"
#include <QSysInfo>
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QFile>
#include <QDir>

using namespace fosd::logging;
QJsonObject SystemInfoCollector::collect(const QString&dir,const QString&ver){QJsonObject o{{"appName",QCoreApplication::applicationName()},{"appVersion",ver},{"osPrettyName",QSysInfo::prettyProductName()},{"osProductType",QSysInfo::productType()},{"osProductVersion",QSysInfo::productVersion()},{"cpuArchitecture",QSysInfo::currentCpuArchitecture()},{"qtVersion",qVersion()},{"collectedAtUtc",QDateTime::currentDateTimeUtc().toString(Qt::ISODate)}};QFile f(QDir(dir).filePath("config/BUILD-INFO.json"));if(f.open(QIODevice::ReadOnly))o.insert("buildInfo",QJsonDocument::fromJson(f.readAll()).object());return o;}


