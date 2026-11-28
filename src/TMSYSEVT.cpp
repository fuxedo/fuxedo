// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// TMSYSEVT server: system event subscriptions. Shares its implementation
// with TMUSREVT in evsrv.cpp; the binary name selects the database file
// (tmsysevt.dat).

#include <cstddef>

#include <atmi.h>
#include "servermain.h"

namespace fux {
namespace evsrv {
int init(int argc, char *argv[]);
void done();
}  // namespace evsrv
}  // namespace fux

static int tmsysevt_svrinit(int argc, char *argv[]) { return fux::evsrv::init(argc, argv); }
static void tmsysevt_svrdone() { fux::evsrv::done(); }

static struct tmdsptchtbl_t _tmdsptchtbl[] = {
    {NULL, NULL, NULL, 0, 0, NULL}};

static struct tmsvrargs_t tmsvrargs =
    fuxedo_server_args(nullptr, _tmdsptchtbl, false, tmsysevt_svrinit, tmsysevt_svrdone);
static struct tmsvrargs_t *_tmgetsvrargs() { return &tmsvrargs; }

extern "C" int _TMSYSEVT_main(int argc, char **argv) {
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, _tmgetsvrargs());
}
