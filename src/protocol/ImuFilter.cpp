#include "ImuFilter.h"
#include <algorithm>
#include <cmath>

namespace fosd {
namespace protocol {
namespace {

using Quaternion = std::array<double, 4>;

constexpr double MinNorm = 1e-8;
constexpr double SlerpLinearThreshold = 0.9995;

bool normalizeQuaternion(const Quaternion &q, Quaternion &unit) {
    double sumSq = 0.0;
    for (double v : q) {
        if (!std::isfinite(v))
            return false;
        sumSq += v * v;
    }
    const double norm = std::sqrt(sumSq);
    if (!std::isfinite(norm) || norm <= MinNorm)
        return false;
    for (size_t i = 0; i < 4; ++i)
        unit[i] = q[i] / norm;
    return true;
}

double dotProduct(const Quaternion &a, const Quaternion &b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
}

Quaternion alignHemisphere(const Quaternion &q, const Quaternion &reference) {
    if (dotProduct(q, reference) >= 0.0)
        return q;
    return {{-q[0], -q[1], -q[2], -q[3]}};
}

Quaternion slerp(const Quaternion &from, const Quaternion &to, double alpha) {
    const Quaternion target = alignHemisphere(to, from);
    const double cosHalfTheta = std::max(0.0, std::min(1.0, dotProduct(from, target)));
    Quaternion blended{};
    if (cosHalfTheta > SlerpLinearThreshold) {
        const double w0 = 1.0 - alpha;
        const double w1 = alpha;
        for (size_t i = 0; i < 4; ++i)
            blended[i] = w0 * from[i] + w1 * target[i];
    } else {
        const double halfTheta = std::acos(cosHalfTheta);
        const double sinHalfTheta = std::sin(halfTheta);
        const double w0 = std::sin((1.0 - alpha) * halfTheta) / sinHalfTheta;
        const double w1 = std::sin(alpha * halfTheta) / sinHalfTheta;
        for (size_t i = 0; i < 4; ++i)
            blended[i] = w0 * from[i] + w1 * target[i];
    }
    Quaternion unit{};
    return normalizeQuaternion(blended, unit) ? unit : target;
}

} // namespace

ImuQuaternionFilter::ImuQuaternionFilter(const ImuFilterSettings &settings)
    : m_settings(settings) {
}

void ImuQuaternionFilter::setSettings(const ImuFilterSettings &settings) {
    if (settings == m_settings)
        return;
    m_settings = settings;
    reset();
}

void ImuQuaternionFilter::reset() {
    for (auto &channel : m_channels) {
        channel.window.clear();
        channel.hasLowPassState = false;
        channel.lowPassState = {{1.0, 0.0, 0.0, 0.0}};
    }
}

void ImuQuaternionFilter::resetChannel(quint8 address) {
    if (address < core::ImuFirstAddress || address > core::ImuLastAddress)
        return;
    auto &channel = m_channels[size_t(address - core::ImuFirstAddress)];
    channel.window.clear();
    channel.hasLowPassState = false;
    channel.lowPassState = {{1.0, 0.0, 0.0, 0.0}};
}

core::ImuQuaternionSample ImuQuaternionFilter::filterSample(
    const core::ImuQuaternionSample &sample) {
    if (sample.address < core::ImuFirstAddress || sample.address > core::ImuLastAddress)
        return sample;

    const bool useMovingAverage =
        m_settings.movingAverageEnabled && m_settings.movingAverageWindow > 1;
    const bool useLowPass = m_settings.lowPassEnabled && std::isfinite(m_settings.lowPassAlpha) &&
                            m_settings.lowPassAlpha > 0.0 && m_settings.lowPassAlpha < 1.0;

    if (!useMovingAverage && !useLowPass)
        return sample;

    Quaternion current{};
    if (!normalizeQuaternion(sample.quaternionWxyz, current))
        return sample;

    auto &channel = m_channels[size_t(sample.address - core::ImuFirstAddress)];

    // Stage 1: Sliding moving-average filter on unit quaternions.
    if (useMovingAverage) {
        if (!channel.window.empty())
            current = alignHemisphere(current, channel.window.back());
        channel.window.push_back(current);
        const size_t maxWindow = size_t(std::max(1, m_settings.movingAverageWindow));
        while (channel.window.size() > maxWindow)
            channel.window.pop_front();

        const Quaternion &anchor = channel.window.back();
        Quaternion sum{{0.0, 0.0, 0.0, 0.0}};
        for (const auto &entry : channel.window) {
            const Quaternion aligned = alignHemisphere(entry, anchor);
            for (size_t i = 0; i < 4; ++i)
                sum[i] += aligned[i];
        }
        Quaternion averaged{};
        if (normalizeQuaternion(sum, averaged))
            current = averaged;
    }

    // Stage 2: First-order geodesic (SLERP) low-pass filter.
    if (useLowPass) {
        if (!channel.hasLowPassState) {
            channel.lowPassState = current;
            channel.hasLowPassState = true;
        } else {
            channel.lowPassState = slerp(channel.lowPassState, current, m_settings.lowPassAlpha);
        }
        current = channel.lowPassState;
    }

    core::ImuQuaternionSample filtered = sample;
    filtered.quaternionWxyz = current;
    return filtered;
}

core::ImuFrame ImuQuaternionFilter::filterFrame(const core::ImuFrame &frame) {
    core::ImuFrame filtered = frame;
    for (auto &sample : filtered.samples)
        sample = filterSample(sample);
    return filtered;
}

} // namespace protocol
} // namespace fosd
