#pragma once
#include "../interfaces/LoggingTypes.h"
#include <QMutex>
#include <QFile>
#include <functional>
#include <atomic>
namespace fosd::logging {
class RotatingFileSink { public: explicit RotatingFileSink(const LoggingSettings &settings={}); ~RotatingFileSink(); bool open(); void write(const QString&); void flush(); void setClock(std::function<QDateTime()>); void setMaxFileSizeBytes(qint64); void flushNativeHandle(); QString directory() const{return m_directory;} private: void rotateIfNeeded(); void prune(); LoggingSettings m_settings; QString m_directory; QFile m_file; QMutex m_mutex; std::function<QDateTime()> m_clock; qint64 m_limit; std::atomic<void*> m_native{nullptr}; QString m_day; };
}
