#pragma once

#include "replay/interfaces/IReplayReader.h"
#include <QMap>
#include <QVector>

namespace fosd {
namespace replay {

// Reads fosd.imu.v2 datasets (sibling *_0x*.csv files or single SQLite DB with
// imu_0x* tables) and aligns asynchronous per-address streams using strict
// Zero-Order Hold (latest sample <= playhead timestamp).
class ImuReplayReader final : public IReplayReader {
public:
    static bool hasSiblingCsvFiles(const QString &basePath);

    bool open(const QString &path, QString *error) override;
    void close() override;
    bool isOpen() const override {
        return !m_timelineMs.isEmpty();
    }
    const ReplayMeta &meta() const override {
        return m_meta;
    }
    qint64 frameCount() const override {
        return m_timelineMs.size();
    }
    bool readFrameAt(qint64 index, ReplayFrame *out, QString *error) override;
    qint64 findIndexByTime(qint64 timestampMs) const override;

private:
    bool loadCsvSet(const QString &path, QString *error);
    bool loadSqlite(const QString &path, QString *error);
    void finalizeTimeline();

    ReplayMeta m_meta;
    QMap<quint8, QVector<core::ImuQuaternionSample>> m_streams;
    QVector<qint64> m_timelineMs;
    QDateTime m_originUtc;
};

} // namespace replay
} // namespace fosd
