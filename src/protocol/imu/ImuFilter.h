#pragma once

#include "config/interfaces/CoreParameters.h"
#include "core/models/ImuFrame.h"
#include <array>
#include <deque>

namespace fosd {
namespace protocol {

// Per-sensor quaternion filter for the eight-device IMU bus.
// Applies an optional sliding moving-average stage followed by an optional
// first-order geodesic (SLERP) low-pass stage, with antipodal hemisphere
// alignment so q and -q never cause 180-degree discontinuities.
class ImuQuaternionFilter final {
public:
    explicit ImuQuaternionFilter(const ImuFilterSettings &settings = {});

    const ImuFilterSettings &settings() const {
        return m_settings;
    }
    void setSettings(const ImuFilterSettings &settings);
    void reset();
    void resetChannel(quint8 address);

    core::ImuQuaternionSample filterSample(const core::ImuQuaternionSample &sample);
    core::ImuFrame filterFrame(const core::ImuFrame &frame);

private:
    struct ChannelState {
        std::deque<std::array<double, 4>> window;
        bool hasLowPassState = false;
        std::array<double, 4> lowPassState{{1.0, 0.0, 0.0, 0.0}};
    };

    ImuFilterSettings m_settings;
    std::array<ChannelState, core::ImuCount> m_channels;
};

} // namespace protocol
} // namespace fosd
