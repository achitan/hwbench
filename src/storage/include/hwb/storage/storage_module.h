#pragma once

#include <memory>

#include "hwb/framework/module.h"

namespace hwb {

// For every disk with a mounted fixed volume:
//   SSD <-> RAM          sequential unbuffered read / write of a temporary file
//   SSD -> RAM -> GPU    the same file streamed into every GPU, through every GPU API
std::unique_ptr<IBenchmarkModule> makeStorageModule();

}  // namespace hwb
