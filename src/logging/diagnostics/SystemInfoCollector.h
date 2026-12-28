#pragma once
#include <QJsonObject>
namespace fosd::logging { class SystemInfoCollector { public: static QJsonObject collect(const QString&appDir={},const QString&version={}); }; }
