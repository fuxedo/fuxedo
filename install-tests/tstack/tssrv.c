#define _GNU_SOURCE
#include <pthread.h>
#if defined(__sun)
#include <thread.h>
#endif
#include <stdio.h>
#include <atmi.h>

void STACKQRY(TPSVCINFO *rqst) {
  pthread_attr_t attr;
  size_t sz = 0;
#if defined(__sun)
  // no pthread_attr_get_np on Solaris 10; thr_stksegment reports the
  // calling thread's own stack
  stack_t seg;
  thr_stksegment(&seg);
  sz = seg.ss_size;
#elif defined(_AIX)
  pthread_attr_get_np(pthread_self(), &attr);
  pthread_attr_getstacksize(&attr, &sz);
  pthread_attr_destroy(&attr);
#else
  pthread_getattr_np(pthread_self(), &attr);
  pthread_attr_getstacksize(&attr, &sz);
  pthread_attr_destroy(&attr);
#endif
  char *p = tpalloc("STRING", NULL, 64);
  snprintf(p, 64, "%zu", sz);
  { struct timespec ts = {0, 300000000}; nanosleep(&ts, NULL); }
  tpreturn(TPSUCCESS, 0, p, 0, 0);
}
