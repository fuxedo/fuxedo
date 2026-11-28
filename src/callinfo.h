#pragma once
// This file is part of Fuxedo
// Copyright (C) 2026 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <fml32.h>

#include <vector>

#include "ipc.h"

namespace fux::callinfo {

// per-buffer attachment behind tpsetcallinfo/tpgetcallinfo; the blob is
// the raw FML32 image of the info buffer
void set(char *buf, const FBFR32 *ci);
bool get(char *buf, std::vector<char> &out);
void erase(char *buf);
void move(char *from, char *to);

// server dispatch context: a request that arrives with callinfo makes
// every outgoing call of that dispatch inherit it (pinned against
// Oracle 12.2.2); clients never have one
void set_dispatch(const std::vector<char> *ci);
bool dispatch_context(std::vector<char> &out);

// after set_data on an outgoing request: the buffer's own attachment,
// else the dispatch context, rides in the envelope
void stash(fux::ipc::msg &m, char *buf);
// after set_data on a reply or conversational send: only the buffer's
// own attachment rides
void stash_reply(fux::ipc::msg &m, char *buf);
// after get_data: the envelope blob becomes the buffer's attachment;
// a blob-less envelope clears any stale attachment on a reused buffer
void fetch(fux::ipc::msg &m, char *buf);

}  // namespace fux::callinfo
