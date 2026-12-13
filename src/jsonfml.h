#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <fml32.h>

#include <string>

#include "json.h"

// JSON <-> FML32 conversion for the REST gateway
// (src/jsonfml.cpp). Object keys resolve through the loaded field
// tables and unknown names fail; null values are omitted; arrays
// become repeated occurrences; nested objects become embedded FML32
// buffers; booleans map to "Y"/"N" for string fields and 1/0 for
// numeric fields; values are coerced to the field's declared type.

namespace fux::jsonfml {

// Builds a fresh FML32 buffer from a JSON object. On failure returns
// nullptr with err describing the offending field. Caller owns the
// buffer (Ffree32).
FBFR32 *to_fml32(const json::Value &v, std::string *err = nullptr);

// Serializes an FML32 buffer. One key per field with occurrences
// grouped into arrays; embedded FML32 recurses; CARRAY values are
// base64. Fields without a resolvable name are skipped, matching the
// XML mapping.
json::Value to_json(FBFR32 *fbfr);

}  // namespace fux::jsonfml
