#pragma once

#include <atmi.h>

int wsl_server_init(int argc, char *argv[], bool jolt_listener = false);
void wsl_server_done();
int fuxjolt_init(int argc, char *argv[]);
void fuxjolt_service(TPSVCINFO *request);
