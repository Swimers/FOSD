#pragma once
#include "../interfaces/LoggingTypes.h"
#include <QString>
namespace fosd::logging { struct SanitizationResult { QString text; int redactedCount=0; }; class LogSanitizer { public: explicit LogSanitizer(const QString&appDir={},const QString&modelRoot={}); QString sanitizeText(const QString&,SanitizationSummary*)const; QString sanitizeIni(const QString&,SanitizationSummary*)const; static SanitizationResult sanitize(const QString&); static QString sanitizePath(const QString&); private: QString m_app,m_model,m_user; }; }


