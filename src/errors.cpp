// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Out-of-line destructor definitions for the project's exception types.
// Each destructor is the class's key function, so the typeinfo and vtable
// are emitted into exactly this object; with inline destructor bodies every
// user object carries a duplicate emission and AIX ld drops them all.

#include "basic_parser.h"
#include "extreader.h"
#include "fs.h"
#include "fux.h"
#include "qm.h"

basic_parser_error::~basic_parser_error() = default;
extreader::unknown_field::~unknown_field() = default;
#ifdef FUX_FS_SHIM
fuxfs::filesystem_error::~filesystem_error() = default;
#endif
fux::fml32buf_error::~fml32buf_error() = default;
fux::xatmi_error::~xatmi_error() = default;
fux::qm::qm_error::~qm_error() = default;
