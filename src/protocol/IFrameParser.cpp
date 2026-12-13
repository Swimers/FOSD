#include "IFrameParser.h"
#include "parsers/MPWavelengthParser.h"
#include "parsers/JCSWavelengthParser.h"

namespace fosd {
namespace protocol {
FrameParsers createFrameParsers() {
    FrameParsers parsers;
    parsers.emplace_back(new MPWavelengthParser);
    parsers.emplace_back(new JCSWavelengthParser);
    return parsers;
}
} // namespace protocol
} // namespace fosd
