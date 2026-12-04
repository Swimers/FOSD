#pragma once

#include "FrameData.h"
#include <array>

namespace fosd {
namespace core {

constexpr quint8 ImuFirstAddress = 0x50;
constexpr quint8 ImuLastAddress = 0x57;
constexpr int ImuCount = ImuLastAddress - ImuFirstAddress + 1;

struct ImuQuaternionSample {
    quint8 address = 0;
    std::array<double, 4> quaternionWxyz{{0.0, 0.0, 0.0, 0.0}};
    QDateTime receivedAtUtc;
};

// One complete polling round. Samples are ordered by Modbus address and carry
// host reception times. The bus reads the sensors sequentially.
struct ImuFrame final : FrameData {
    quint64 sequence = 0;
    std::array<ImuQuaternionSample, ImuCount> samples;
};

} // namespace core
} // namespace fosd

Q_DECLARE_METATYPE(fosd::core::ImuQuaternionSample)
