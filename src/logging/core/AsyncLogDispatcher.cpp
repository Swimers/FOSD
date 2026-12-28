#include "AsyncLogDispatcher.h"
#include <QDateTime>
#include <QThread>
#include <QDebug>
#include <cstdio>
using namespace fosd::logging;
static const char* levelName(QtMsgType t){switch(t){case QtDebugMsg:return "DEBUG";case QtInfoMsg:return "INFO";case QtWarningMsg:return "WARNING";case QtCriticalMsg:return "CRITICAL";case QtFatalMsg:return "FATAL";}return "INFO";}
AsyncLogDispatcher::AsyncLogDispatcher(const LoggingSettings&s):m_settings(s),m_sink(s){}
AsyncLogDispatcher::~AsyncLogDispatcher(){stop();}
void AsyncLogDispatcher::start(){std::lock_guard<std::mutex>l(m_mutex);if(m_running)return;m_sink.open();m_stopping=false;m_running=true;m_thread=std::thread(&AsyncLogDispatcher::run,this);}
void AsyncLogDispatcher::enqueue(QtMsgType t, const QMessageLogContext &c, const QString &m) {
    if (!m_running)
        start();
    if (!m_settings.enabled || static_cast<int>(t) < static_cast<int>(m_settings.minLevel))
        return;
    const QString category = c.category && *c.category ? QString::fromUtf8(c.category) : QStringLiteral("default");
    QString line = QStringLiteral("%1 [%2] [tid:%3] [%4] %5")
                       .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs), levelName(t))
                       .arg(quintptr(reinterpret_cast<quintptr>(QThread::currentThreadId())))
                       .arg(category, m);
    if (c.file && *c.file)
        line += QStringLiteral(" (%1:%2)").arg(QString::fromUtf8(c.file).section('/', -1)).arg(c.line);
    std::unique_lock<std::mutex> l(m_mutex);
    if (m_queue.size() >= m_capacity && t <= QtInfoMsg) { m_dropped.fetch_add(1); return; }
    if (t >= QtWarningMsg) m_priority.push_back({t, line}); else m_queue.push_back({t, line});
    m_cv.notify_one();
}
void AsyncLogDispatcher::run(){std::unique_lock<std::mutex>l(m_mutex);auto last=std::chrono::steady_clock::now();size_t batch=0;while(!m_stopping||!m_queue.empty()||!m_priority.empty()){m_cv.wait_for(l,std::chrono::milliseconds(500),[&]{return m_stopping||!m_queue.empty()||!m_priority.empty();});while(!m_priority.empty()||!m_queue.empty()){Record r=!m_priority.empty()?m_priority.front():m_queue.front();if(!m_priority.empty())m_priority.pop_front();else m_queue.pop_front();l.unlock();m_sink.write(r.line);++batch;if(r.type>=QtWarningMsg||batch>=64){m_sink.flush();batch=0;}l.lock();++m_written;m_done.notify_all();}if(batch&&std::chrono::steady_clock::now()-last>=std::chrono::milliseconds(500)){l.unlock();m_sink.flush();l.lock();batch=0;last=std::chrono::steady_clock::now();}}l.unlock();m_sink.flush();}
void AsyncLogDispatcher::flush(){std::unique_lock<std::mutex>l(m_mutex);auto target=m_written+m_queue.size()+m_priority.size();m_cv.notify_one();m_done.wait_for(l,std::chrono::seconds(5),[&]{return m_written>=target&&m_queue.empty()&&m_priority.empty();});l.unlock();m_sink.flush();}
void AsyncLogDispatcher::stop(){ {std::lock_guard<std::mutex>l(m_mutex);if(!m_running)return;m_stopping=true;}m_cv.notify_one();if(m_thread.joinable())m_thread.join();m_running=false;}

