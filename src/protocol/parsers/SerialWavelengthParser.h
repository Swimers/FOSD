#pragma once

#include "protocol/interfaces/IFrameParser.h"

namespace fosd {
namespace protocol {

// Parses newline-delimited serial wavelength cycles formatted as:
//   CH<n>_S<i>=<wavelength>
// where 0-based channel/sensor indices are mapped to 1-based WavelengthRecord IDs.
class SerialWavelengthParser final : public IFrameParser {
public:
    QString protocolId() const override;
    bool matches(const QByteArray &packet) const override;
    core::FrameDataPtr parse(const QByteArray &packet, QString *error = nullptr) const override;
};

} // namespace protocol
} // namespace fosd
