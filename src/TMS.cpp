#include <atmi.h>
#include <stdio.h>
#include <xa.h>
#include "servermain.h"
#include "qm.h"

#if defined(__cplusplus)
extern "C" {
#endif
void TM(TPSVCINFO *);
int _tmrunserver(int);
extern struct xa_switch_t tmnull_switch;
extern int _tmbuilt_with_thread_option;
#if defined(__cplusplus)
}
#endif

static struct tmdsptchtbl_t _tmdsptchtbl[] = {{".TM", "TM", TM, 0, 0, NULL},
                                              {NULL, NULL, NULL, 0, 0, NULL}};
static struct tmsvrargs_t tmsvrargs =
    fuxedo_server_args(&tmnull_switch, _tmdsptchtbl, true);
static struct tmsvrargs_t *_tmgetsvrargs() { return &tmsvrargs; }

extern "C" int _TMS_main(int argc, char **argv) {
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, _tmgetsvrargs());
}

extern "C" int _TMS_QM_main(int argc, char **argv) {
  static struct tmsvrargs_t args =
      fuxedo_server_args(&tuxq_switch, _tmdsptchtbl, true);
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, &args);
}
