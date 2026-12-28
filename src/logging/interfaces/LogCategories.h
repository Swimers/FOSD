#pragma once
#include <QLoggingCategory>
#include <QDateTime>
#include <QMutex>
#include <atomic>
Q_DECLARE_LOGGING_CATEGORY(fosdApp)
Q_DECLARE_LOGGING_CATEGORY(fosdComm)
Q_DECLARE_LOGGING_CATEGORY(fosdProtocol)
Q_DECLARE_LOGGING_CATEGORY(fosdCalc)
Q_DECLARE_LOGGING_CATEGORY(fosdStorage)
Q_DECLARE_LOGGING_CATEGORY(fosdReplay)
Q_DECLARE_LOGGING_CATEGORY(fosdVis)
Q_DECLARE_LOGGING_CATEGORY(fosdUi)
Q_DECLARE_LOGGING_CATEGORY(fosdUpdater)
#define FOSD_LOG_THROTTLED_IMPL(category, logger, intervalMs, messageExpr) do { static QMutex _m; static qint64 _last=0; static quint64 _supp=0; QMutexLocker _l(&_m); qint64 _now=QDateTime::currentMSecsSinceEpoch(); if(_last==0||_now-_last>=intervalMs){ auto _msg=(messageExpr); if(_supp) _msg += QStringLiteral(" (suppressed %1 similar messages)").arg(_supp); _supp=0; _last=_now; logger(category) << _msg; } else ++_supp; } while(false)
#define FOSD_LOG_INFO_THROTTLED(c,i,m) FOSD_LOG_THROTTLED_IMPL(c,qCInfo,i,m)
#define FOSD_LOG_WARN_THROTTLED(c,i,m) FOSD_LOG_THROTTLED_IMPL(c,qCWarning,i,m)
#define FOSD_LOG_ERROR_THROTTLED(c,i,m) FOSD_LOG_THROTTLED_IMPL(c,qCCritical,i,m)

