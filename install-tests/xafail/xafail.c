// Scripted XA resource manager for failure injection (pinned
// xabackend analog). Plain XA, portable across Tuxedo-compatible
// stacks: buildtms -r XAFAIL links this switch, the knob is the
// XAFAIL_AT env bitmask: 1 = xa_start fails, 2 = xa_prepare fails,
// 4 = xa_commit fails. Default behavior matches the null switch.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xa.h>

// the knob file path arrives in OPENINFO after "XAFAIL:"; re-read on
// every call so the test can flip it between phases without rebooting
static char knobfile[512];
static unsigned long knob() {
  if (knobfile[0] == '\0') {
    return 0;
  }
  FILE *f = fopen(knobfile, "r");
  if (f == NULL) {
    return 0;
  }
  unsigned long v = 0;
  if (fscanf(f, "%lu", &v) != 1) {
    v = 0;
  }
  fclose(f);
  return v;
}

static int xa_open(char *info, int arg2, long arg3) {
  (void)arg2;
  (void)arg3;
  if (info != NULL) {
    snprintf(knobfile, sizeof(knobfile), "%s", info);
  }
  return XA_OK;
}
static int xa_close(char *info, int arg2, long arg3) {
  (void)info;
  (void)arg2;
  (void)arg3;
  return XA_OK;
}
static int xa_start(XID *xid, int arg2, long arg3) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  return (knob() & 1) ? XAER_RMERR : XA_OK;
}
static int xa_end(XID *xid, int arg2, long arg3) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  return XA_OK;
}
static int xa_rollback(XID *xid, int arg2, long arg3) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  return XA_OK;
}
static int xa_prepare(XID *xid, int arg2, long arg3) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  return (knob() & 2) ? XAER_RMERR : XA_RDONLY;
}
static int xa_commit(XID *xid, int arg2, long arg3) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  return (knob() & 4) ? XAER_RMERR : XA_OK;
}
static int xa_recover(XID *xid, long arg2, int arg3, long arg4) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  (void)arg4;
  return 0;
}
static int xa_forget(XID *xid, int arg2, long arg3) {
  (void)xid;
  (void)arg2;
  (void)arg3;
  return XA_OK;
}
static int xa_complete(int *arg1, int *arg2, int arg3, long arg4) {
  (void)arg1;
  (void)arg2;
  (void)arg3;
  (void)arg4;
  return XA_OK;
}

struct xa_switch_t xa_fail_switch = {
    "XAFAIL", TMNOFLAGS, 0, xa_open,     xa_close,   xa_start,   xa_end,
    xa_rollback,          xa_prepare,     xa_commit,  xa_recover, xa_forget,
    xa_complete};
