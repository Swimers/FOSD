#pragma once
#include "RotatingFileSink.h"
#include <QLoggingCategory>
#include <deque>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
namespace fosd::logging {
class AsyncLogDispatcher { public: explicit AsyncLogDispatcher(const LoggingSettings& s=LoggingSettings()); ~AsyncLogDispatcher(); void start(); void stop(); void shutdown(){stop();} void enqueue(QtMsgType,const QMessageLogContext&,const QString&); void flush(); void flushNativeHandle(){m_sink.flushNativeHandle();} void setMaxQueueSize(size_t n){std::lock_guard<std::mutex> l(m_mutex);m_capacity=n;} LoggingSettings settings()const{return m_settings;} QString directory() const { return m_sink.directory(); } quint64 droppedCount()const{return m_dropped.load();} private: LoggingSettings m_settings; struct Record{QtMsgType type;QString line;}; void run(); RotatingFileSink m_sink; std::deque<Record> m_queue,m_priority; std::thread m_thread; mutable std::mutex m_mutex; std::condition_variable m_cv; std::condition_variable m_done; size_t m_capacity=4096; bool m_running=false,m_stopping=false; quint64 m_sequence=0,m_written=0; std::atomic<quint64> m_dropped{0}; };
}

