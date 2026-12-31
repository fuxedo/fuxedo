// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#pragma once

namespace fux::impexp {

// the platform's FML32 allocation classes (1024 floor, 4-byte steps)
long oracle_buflen(long n);

// does this buffer type export in the platform DER format
bool der_type(const char *type);

// export a tpalloc'd buffer in the platform DER wire format; narrow
// follows the pinned 12.x/22.x long-field rules
int export_buffer(char *ibuf, long ilen, char *ostr, long *olen, long flags,
                  bool narrow, bool is221);

// does this wire image look like the platform DER format (used to
// choose between the DER and legacy fuxedo import paths)
bool looks_like_der(const char *data, long len, bool text);

// parse a DER wire image; allocates *obuf when null
int import_buffer(const char *wire, long wlen, char **obuf, long *olen,
                  bool text, bool narrow, bool is221);

}  // namespace fux::impexp
