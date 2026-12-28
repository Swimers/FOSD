#include "RotatingFileSink.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <io.h>
#include <windows.h>
#endif

namespace fosd::logging {

RotatingFileSink::RotatingFileSink(const LoggingSettings &settings)
    : m_settings(settings)
    , m_limit(qint64(settings.maxFileSizeMb) * 1024 * 1024)
    , m_clock([] { return QDateTime::currentDateTime(); })
{
    m_directory = settings.directory;
    if (m_directory.isEmpty())
        m_directory = qEnvironmentVariable("FOSD_LOG_DIR");
    if (m_directory.isEmpty())
        m_directory = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("logs"));
}

RotatingFileSink::~RotatingFileSink()
{
    flush();
}

void RotatingFileSink::setClock(std::function<QDateTime()> clock)
{
    m_clock = std::move(clock);
}

void RotatingFileSink::setMaxFileSizeBytes(qint64 bytes)
{
    m_limit = bytes;
}

bool RotatingFileSink::open()
{
    QMutexLocker lock(&m_mutex);
    QDir directory(m_directory);
    if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
        m_directory = QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
                          .filePath(QStringLiteral("FOSD/logs"));
        directory = QDir(m_directory);
        if (!directory.exists() && !directory.mkpath(QStringLiteral(".")))
            return false;
    }

    m_day = m_clock().toString(QStringLiteral("yyyyMMdd"));
    m_file.setFileName(directory.filePath(QStringLiteral("fosd-%1.log").arg(m_day)));
    if (!m_file.open(QIODevice::Append | QIODevice::Text))
        return false;

#ifdef Q_OS_WIN
    m_native.store(reinterpret_cast<void *>(_get_osfhandle(m_file.handle())),
                   std::memory_order_release);
#endif
    prune();
    return true;
}

void RotatingFileSink::prune()
{
    QDir directory(m_directory);
    const QDate cutoff = m_clock().date().addDays(-qMax(1, m_settings.retentionDays));
    QStringList files = directory.entryList({QStringLiteral("fosd-*.log")}, QDir::Files,
                                            QDir::Time);
    for (const QString &name : files) {
        const QFileInfo info(directory.filePath(name));
        QDate date = info.lastModified().date();
        const QDate parsed = QDate::fromString(name.mid(5, 8), QStringLiteral("yyyyMMdd"));
        if (parsed.isValid())
            date = parsed;
        if (date < cutoff)
            directory.remove(name);
    }

    files = directory.entryList({QStringLiteral("fosd-*.log")}, QDir::Files, QDir::Time);
    const int keep = qMax(1, m_settings.maxFiles);
    for (int index = keep; index < files.size(); ++index)
        directory.remove(files.at(index));
}

void RotatingFileSink::rotateIfNeeded()
{
    const QString day = m_clock().toString(QStringLiteral("yyyyMMdd"));
    if (day != m_day) {
        m_file.close();
        m_native.store(nullptr, std::memory_order_release);
        QDir directory(m_directory);
        m_day = day;
        m_file.setFileName(directory.filePath(QStringLiteral("fosd-%1.log").arg(day)));
        if (m_file.open(QIODevice::Append | QIODevice::Text)) {
#ifdef Q_OS_WIN
            m_native.store(reinterpret_cast<void *>(_get_osfhandle(m_file.handle())),
                           std::memory_order_release);
#endif
        }
        prune();
        return;
    }

    if (m_file.size() < m_limit)
        return;

    m_file.close();
    m_native.store(nullptr, std::memory_order_release);
    QDir directory(m_directory);
    const QString base = directory.filePath(QStringLiteral("fosd-%1").arg(m_day));
    for (int index = m_settings.maxFiles - 1; index >= 1; --index) {
        const QString source = base + QStringLiteral(".%1.log").arg(index);
        const QString destination = base + QStringLiteral(".%1.log").arg(index + 1);
        if (QFile::exists(source))
            QFile::rename(source, destination);
    }
    QFile::rename(base + QStringLiteral(".log"), base + QStringLiteral(".1.log"));
    m_file.setFileName(directory.filePath(QStringLiteral("fosd-%1.log").arg(day)));
    if (m_file.open(QIODevice::Append | QIODevice::Text)) {
#ifdef Q_OS_WIN
        m_native.store(reinterpret_cast<void *>(_get_osfhandle(m_file.handle())),
                       std::memory_order_release);
#endif
    }
    prune();
}

void RotatingFileSink::write(const QString &line)
{
    if (!m_file.isOpen() && !open())
        return;
    QMutexLocker lock(&m_mutex);
    rotateIfNeeded();
    m_file.write(line.toUtf8());
    m_file.write("\n");
}

void RotatingFileSink::flush()
{
    QMutexLocker lock(&m_mutex);
    if (m_file.isOpen())
        m_file.flush();
}

void RotatingFileSink::flushNativeHandle()
{
    void *handle = m_native.load(std::memory_order_acquire);
#ifdef Q_OS_WIN
    if (handle && handle != INVALID_HANDLE_VALUE)
        FlushFileBuffers(reinterpret_cast<HANDLE>(handle));
#else
    Q_UNUSED(handle)
#endif
}

} // namespace fosd::logging