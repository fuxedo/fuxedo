#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// Field definitions for event buffers, the FML32 payloads delivered to
// event subscribers by the system event server (TMSYSEVT) for
// .SysServer* postings. The field numbers are fixed compatibility
// constants shared with the platform: they must not be renumbered.
//
// The buffers also carry the failing server's T_SERVER MIB record
// (tpadm.h fields, TA_CLASS=T_SERVER) alongside the fields below.

#include "fml32.h"

#define TA_EVENT_NAME ((FLDID32)167779160)        /* 7000, string */
#define TA_EVENT_SEVERITY ((FLDID32)167779161)    /* 7001, string */
#define TA_EVENT_LMID ((FLDID32)167779162)        /* 7002, string */
#define TA_EVENT_TIME ((FLDID32)33561435)         /* 7003, long */
#define TA_EVENT_USEC ((FLDID32)33561436)         /* 7004, long */
#define TA_EVENT_DESCRIPTION ((FLDID32)167779165) /* 7005, string */
#define TA_ERROR_STRING ((FLDID32)167779166)      /* 7006, string */
