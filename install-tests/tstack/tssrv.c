#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <atmi.h>

void STACKQRY(TPSVCINFO *rqst) {
  pthread_attr_t attr;
  size_t sz = 0;
  pthread_getattr_np(pthread_self(), &attr);
  pthread_attr_getstacksize(&attr, &sz);
  pthread_attr_destroy(&attr);
  char *p = tpalloc("STRING", NULL, 64);
  snprintf(p, 64, "%zu", sz);
  { struct timespec ts = {0, 300000000}; nanosleep(&ts, NULL); }
  tpreturn(TPSUCCESS, 0, p, 0, 0);
}
