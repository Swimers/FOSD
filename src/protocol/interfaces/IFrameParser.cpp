#include "protocol/interfaces/IFrameParser.h"
#include "parsers/MPWavelengthParser.h"
#include "parsers/JCSWavelengthParser.h"
#include "parsers/SerialWavelengthParser.h"

namespace fosd {
namespace protocol {
FrameParsers createFrameParsers() {
    FrameParsers parsers;
    parsers.emplace_back(new MPWavelengthParser);
    parsers.emplace_back(new JCSWavelengthParser);
    parsers.emplace_back(new SerialWavelengthParser);
    return parsers;
}
} // namespace protocol
} // namespace fosd
