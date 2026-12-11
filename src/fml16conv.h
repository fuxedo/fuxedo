#pragma once

#include <fml.h>
#include <fml32.h>

namespace fux::fml16 {

FBFR32 *to_fml32(FBFR *src);
int from_fml32(FBFR *dest, FBFR32 *src);
void error(int err);
int map_error();

}  // namespace fux::fml16
