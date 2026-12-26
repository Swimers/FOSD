#pragma once

#include "storage/interfaces/IStorageWriter.h"

namespace fosd {
namespace storage {

std::unique_ptr<IStorageWriter> createStorageWriter(StorageFormat format);

} // namespace storage
} // namespace fosd
