// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// atmi.h must stand alone the way Oracle's does: including only atmi.h
// has to provide the FML32 types (FLDID32, FBFR32) that tp* signatures
// and application code rely on. Compile-time pin; runs on both stacks.

#include "test-runner.h"

#include <atmi.h>

TEST_CASE("atmi.h provides FML32 types") {
  FLDID32 id = Fmkfldid32(FLD_STRING, 1);
  REQUIRE(Fldtype32(id) == FLD_STRING);
  REQUIRE(sizeof(FBFR32 *) == sizeof(void *));
}
