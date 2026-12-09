#include <atmi.h>
#include <string.h>

int _tmrunserver(int);

void IMPLIED(TPSVCINFO *svcinfo) {
  strcpy(svcinfo->data, "PONG");
  tpreturn(TPSUCCESS, 0, svcinfo->data, 5, 0);
}

int tpsvrinit(int argc, char **argv) {
  (void)argc;
  (void)argv;
  return 0;
}

void tpsvrdone(void) {}
int tpsvrthrinit(int argc, char **argv) {
  (void)argc;
  (void)argv;
  return 0;
}
void tpsvrthrdone(void) {}

static struct tmdsptchtbl_t dispatch[] = {
    {"", "IMPLIED", IMPLIED, 0, 0, NULL},
    {NULL, NULL, NULL, 0, 0, NULL},
};

static struct tmsvrargs_t server_args = {
    NULL, dispatch, 0, tpsvrinit, tpsvrdone, _tmrunserver,
    NULL, NULL, NULL, NULL, NULL, tpsvrthrinit, tpsvrthrdone, NULL};

int main(int argc, char **argv) {
  return _tmstartserver(argc, argv, &server_args);
}
