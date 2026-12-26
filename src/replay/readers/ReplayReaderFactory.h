#pragma once

#include "replay/interfaces/IReplayReader.h"
#include <memory>

namespace fosd {
namespace replay {

std::unique_ptr<IReplayReader> createReplayReader(const QString &path, QString *error);

} // namespace replay
} // namespace fosd
