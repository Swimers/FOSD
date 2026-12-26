#pragma once

#include "replay/interfaces/ReplayTypes.h"

namespace fosd {
namespace replay {

class IReplayReader {
public:
    IReplayReader() = default;
    IReplayReader(const IReplayReader &) = delete;
    IReplayReader &operator=(const IReplayReader &) = delete;
    virtual ~IReplayReader() = default;

    virtual bool open(const QString &path, QString *error) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    virtual const ReplayMeta &meta() const = 0;
    virtual qint64 frameCount() const = 0;
    virtual bool readFrameAt(qint64 index, ReplayFrame *out, QString *error) = 0;
    virtual qint64 findIndexByTime(qint64 timestampMs) const = 0;
};

} // namespace replay
} // namespace fosd
