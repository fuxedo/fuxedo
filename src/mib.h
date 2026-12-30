#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <thread>

#include <sys/ipc.h>
#include <sys/shm.h>

#include "cfg.h"
#include "ipc.h"
#include "misc.h"
#include "ubb.h"
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <thread>

#include <sys/ipc.h>
#include <sys/shm.h>

#include "ipc.h"
#include "ubb.h"

// https://docs.oracle.com/cd/E72452_01/tuxedo/docs1222/rf5/rf5.html#1803508

struct transaction_table;
struct event_table;

struct accesser {
  pid_t pid;
  int rpid;
  std::chrono::steady_clock::time_point rpid_timeout;
  std::chrono::steady_clock::time_point login;  // tpinit time, for pclt
  char cltname[MAXTIDENT + 2];  // from TPINIT, for broadcast filtering
  char usrname[MAXTIDENT + 2];

  bool valid() const { return pid != 0; }
  void invalidate() {
    pid = 0;
    rpid = -1;
  }
};

struct t_domain {
  uint32_t ipckey;

  uint32_t trantime;
  uint16_t maxservers;
  uint16_t maxservices;
  uint16_t maxqueues;
  uint16_t maxgroups;
  uint16_t maxaccessers;
  uint16_t blocktime;
  uint16_t sanityscan;

  char master[255 + 1];
  char autotran[1 + 1];
  char state[3 + 1];
  char domainid[30 + 1];
  char ldbal[1 + 1];
};

struct t_machine {
  // char address[30];
  // Does not fit Travis CI machine names like
  // travis-job-639f543d-4c99-47ee-b050-1a08446902d8
  char address[64];
  char lmid[30];
  char tuxconfig[256];
  char tuxdir[256];
  char appdir[256];
  char ulogpfx[256];
  char tlogdevice[256];
  char envfile[256];
  long blocktime;
  long scanunit_ms;     // SCANUNIT in milliseconds
  uint8_t scanunit_ms_units;  // SCANUNIT was given in milliseconds
  long maxwsclients;  // 0 = unlimited unless WSL -x says otherwise
};

struct group {
  uint16_t grpno;
  char srvgrp[30];
  char openinfo[256];
  char closeinfo[256];
  char tmsname[256];
};

enum class state_t : uint8_t {
  INValid = 0,
  MIGrating,
  CLEaning,
  REStarting,
  SUSpended,
  PARtitioned,
  DEAd,
  NEW,
  ACTive,
  INActive,
  undefined
};

struct server {
  uint16_t group_idx;
  uint16_t srvid;
  uint16_t grpno;
  uint16_t mindispatchthreads;
  uint16_t maxdispatchthreads;
  uint16_t curdispatchthreads;
  uint16_t hwdispatchthreads;
  uint16_t numdispatchthreads;
  uint16_t basesrvid;
  uint16_t min;
  uint16_t max;
  uint16_t sequence;  // SEQUENCE, 0 = unset
  bool autostart;
  pid_t pid;
  time_t last_alive_time;
  size_t rqaddr;
  size_t rqaddr_idx;
  state_t state;
  // a shutdown request (.stop) is queued for this server; psr annotates
  // the row ( SHUTDOWN ) like the platform, and it stays set while a
  // wedged server keeps serving after the admin call timed out
  bool shutdown_pending;
  char servername[128];
  char clopt[1024];   // -A
  char envfile[256];  // ""
  char dependson[1024];
  char rcmd[256];
  bool restart;  // "N"
  bool replyq = true;  // REPLYQ=N unsupported for now
  bool secondaryrq = false;
  int reply_msqid = -1;  // private queue, REPLYQ=Y

  long grace;  // 86400
  uint16_t maxgen;
  long threadstacksize;
  bool conv;

  // restart bookkeeping (MAXGEN/RESTART/GRACE); raw shm, zeroed at boot
  uint16_t generation;           // 1 at boot, ++ on each auto-restart
  time_t restart_window_start;   // start of the MAXGEN counting window
  uint16_t restart_count;        // restarts since restart_window_start

  // changetrace level ("" = off); dye label is the part after the last ':'
  char tracelvl[64];

  // runtime statistics (T_SERVER): requests dispatched, transactions
  // begun/committed/aborted here, and the service currently running
  long numreq;
  long numtran;
  long numtrancmt;
  long numtranabt;
  long numenq;  // /Q messages enqueued by this server (TA_NUMENQUEUE)
  long numdeq;  // /Q messages dequeued by this server (TA_NUMDEQUEUE)
  long numload;  // sum of service LOAD units over the requests done
  char currservice[128];
  // the in-flight call, watched by the BBL against SVCTIMEOUT; only
  // meaningful while currservice is non-empty (zeroed shared memory
  // never matches a live dispatch)
  time_t dispatch_time;
  int dispatch_replyq;
  long dispatch_cd;
  long dispatch_service;

  // MAXGEN restarts are allowed per sliding window of grace seconds.
  // Advances the window and consumes one restart slot; false = budget
  // exhausted, do not restart.
  bool consume_restart_slot(time_t now) {
    if (restart_window_start == 0 || now - restart_window_start > grace) {
      restart_window_start = now;
      restart_count = 0;
    }
    if (restart_count >= maxgen) {
      return false;
    }
    restart_count++;
    generation++;
    return true;
  }

  bool is_inactive() const { return state == state_t::INActive; }
};

struct fux_queue {
  char rqaddr[32];
  int msqid;
  int secondary_msqid = -1;
  long mtype;
  long servercnt;

  uint16_t server_idx;
};

struct service {
  long mtype = 0;  // message type for requests to this service, 2^29+idx
  // 256, not XATMI_SERVICE_NAME_LENGTH: 12.2.2 advertises service
  // names well past the 128-byte API struct size (255 verified)
  char servicename[256];
  state_t state;
  char autotran[2];
  long load;
  long prio;
  long blocktime;
  long svctimeout;
  long trantime;
  bool conv = false;
  bool configured = false;  // came from the ubb *SERVICES section
  char buftype[256];
  char routingname[128];
  char signature_required[2];
  char encryption_required[2];
  char buftypeconv[10];  // XML2FML, XML2FML32, NOCONVERT
  char cachingname[32];
  uint64_t revision;

  void modified() { revision++; }
};

// one *ROUTING criteria; the field id and type are resolved by tmloadcf
// so clients evaluate routing without loading field tables. VIEW-buffer
// criteria carry a struct offset instead of a field id.
struct routing_entry {
  char name[128];
  char field[64];
  long fieldid = 0;
  long fldtype = 0;
  char buftype[256];
  char ranges[2048];
  long view_off = -1;  // >= 0: read the value at this struct offset
};

constexpr size_t maxrouting = 32;

struct advertisement {
  size_t service;
  size_t queue;
  size_t server;
  state_t state;
  long numreq;  // bumped per dispatch, the psc "# Done" column
  // 256 like the service table field: 12.2.2 advertises names past
  // the 128-byte API struct size, and the routine defaults to the name
  char routine[256];
  bool secondary = false;  // advertised on the set's secondary queue
  // set by tmadmin suspend so resume restores exactly what suspend hid;
  // an unadvertised service (tmadmin unadv) stays down through suspend
  bool suspended = false;  // raw shm memory is zeroed, no NSDMI here
};


tuxconfig getconfig(fux::cfg::tables *tables = nullptr,
                    ubbconfig *ubb = nullptr);

struct transaction_table;

constexpr auto INVALID_TIME =
    std::chrono::time_point<std::chrono::steady_clock>::max();

const char *to_string(state_t s);
const char *to_string(bool b);
state_t to_state(const std::string_view &s);
bool to_bool(const std::string_view &s);

template <typename T>
struct mibarr {
  size_t off;
  size_t len;
  size_t size;
  uint64_t revision;
  typedef T value_type;
};

template <typename T>
class mibarrptr {
 public:
  mibarrptr(mibarr<T> *p) : p_(p) {}

  mibarr<T> *operator->() { return p_; }
  T &operator[](size_t pos) const {
    return reinterpret_cast<T *>(reinterpret_cast<char *>(p_) + p_->off)[pos];
  }
  T &at(size_t pos) const {
    if (!(pos < p_->size)) {
      throw std::out_of_range("at");
    }
    return (*this)[pos];
  }

  auto size() const { return p_->size; }
  auto length() const { return p_->len; }

 private:
  mibarr<T> *p_;
};

struct mibmem {
  // High 32 bits: initialization state (0 = fresh, 1 = in progress,
  // 2 = ready). Low 32 bits: pid of the initializing process, so a waiter
  // can detect a dead initializer and take over.
  std::atomic<uint64_t> state_pid;

  // sizeof(mibmem) at creation, at a fixed offset: a reader from a
  // different build validates the layout before touching anything past
  // this field, so a stale segment from another version is detected
  // instead of walked through wrong offsets
  uint64_t hdr_size;
  int mainsem;

  // Mix of ipckey and the sizing parameters; a mismatch means the segment
  // belongs to a different configuration and is removed and rebuilt.
  uint64_t fingerprint;

  uint32_t host;
  uint32_t counter __attribute__((aligned(64)));

  tuxconfig conf;
  t_domain domain;
  t_machine mach;

  // domain-wide runtime counters (T_MACHINE): requests dispatched,
  // enqueues, dequeues, transactions begun/committed/aborted
  struct {
    std::atomic<long> numreq;
    std::atomic<long> numenq;
    std::atomic<long> numdeq;
    std::atomic<long> numtran;
    std::atomic<long> numtrancmt;
    std::atomic<long> numtranabt;
  } stats;

  // server instances that did not fit the servers table (MAXSERVERS)
  // at conversion: tmboot reports them as per-server failures, like
  // the platform, and exits 1; only the first few names are kept,
  // enough for the report
  uint32_t dropped_count;
  struct {
    char name[128];
    char clopt[1024];
  } dropped[8];

  mibarr<group> groups;
  mibarr<server> servers;
  mibarr<fux_queue> queues;
  mibarr<service> services;
  mibarr<advertisement> advertisements;
  mibarr<accesser> accessers;
  mibarr<routing_entry> routings;

  size_t transactions_off;
  size_t events_off;
  char data[];

  static constexpr uint64_t ready() { return uint64_t(2) << 32; }
  static constexpr uint64_t in_progress(pid_t pid) {
    return (uint64_t(1) << 32) | uint32_t(pid);
  }
  int state() const { return int(state_pid.load(std::memory_order_acquire) >> 32); }
  // true when this segment was built by a binary with this exact
  // mibmem layout; only then may the arrays past the header be read
  bool layout_ok() const { return hdr_size == sizeof(mibmem); }
  pid_t init_pid() const {
    return pid_t(uint32_t(state_pid.load(std::memory_order_acquire)));
  }
};

namespace fux {
namespace mib {
struct in_heap {};
}  // namespace mib
}  // namespace fux

template <typename T>
class mib_iterator {
 public:
  using iterator_category = std::forward_iterator_tag;
  using value_type = T;
  using difference_type = int;
  using pointer = T *;
  using reference = T &;
};
/*
class iterator
        {
            public:
                typedef iterator self_type;
                typedef T value_type;
                typedef T& reference;
                typedef T* pointer;
                typedef std::forward_iterator_tag iterator_category;
                typedef int difference_type;
                iterator(pointer ptr) : ptr_(ptr) { }
                self_type operator++() { self_type i = *this; ptr_++; return i;
} self_type operator++(int junk) { ptr_++; return *this; } reference operator*()
{ return *ptr_; } pointer operator->() { return ptr_; } bool operator==(const
self_type& rhs) { return ptr_ == rhs.ptr_; } bool operator!=(const self_type&
rhs) { return ptr_ != rhs.ptr_; } private: pointer ptr_;
        };
*/

enum class node_state { not_running, running, stale_removed };

class mib {
 public:
  mib(const fux::cfg::domain &domain);
  mib(const fux::cfg::domain &domain, fux::mib::in_heap);

  static size_t needed(const fux::cfg::domain &domain);

  void validate();
  void remove();

  mibmem *operator->() { return mem_; }

  uint64_t genuid();

  auto &conf() { return mem_->conf; }
  const fux::cfg::domain &cfg() { return cfg_; }
  auto &domain() { return mem_->domain; }
  auto &mach() { return mem_->mach; }
  auto &stats() { return mem_->stats; }
  auto groups() { return mibarrptr<group>(&mem_->groups); }
  auto servers() { return mibarrptr<server>(&mem_->servers); }
  auto queues() { return mibarrptr<fux_queue>(&mem_->queues); }
  auto services() { return mibarrptr<service>(&mem_->services); }
  auto accessers() { return mibarrptr<accesser>(&mem_->accessers); }
  auto routings() { return mibarrptr<routing_entry>(&mem_->routings); }
  auto advertisements() {
    return mibarrptr<advertisement>(&mem_->advertisements);
  }
  transaction_table &transactions() {
    return *reinterpret_cast<transaction_table *>(mem_->data +
                                                  mem_->transactions_off);
  }
  event_table &events() {
    return *reinterpret_cast<event_table *>(mem_->data + mem_->events_off);
  }

  void advertise(const std::string &servicename, size_t queue, size_t server,
                 bool secondary = false, const std::string &routine = "");
  void unadvertise(const std::string &servicename, size_t queue, size_t server);

  // Drop every advertisement owned by a server entry (dead server cleanup
  // before an auto-restart re-advertises).
  void cleanup_server_advertisements(size_t server);
  // clears the per-boot dispatch fields (currservice and the SVCTIMEOUT
  // watch) once the owning process is gone, so a reused entry or a
  // customer report never shows a stale service name
  void reset_server_runtime(size_t server);

  // Runtime service visibility (tmadmin adv/unadv/suspend/resume): flip
  // advertisement state without dropping the record, so the change is
  // reversible and clients see it via the service revision bump.
  // Returns the number of advertisements flipped.
  size_t set_service_advertised(const std::string &servicename,
                                size_t server, bool active);
  size_t set_server_advertisements_active(size_t server, bool active);

  // T_SERVICE visibility: a service with a live (or suspended)
  // advertisement is ACT; a runtime-only service whose last
  // advertisement died drops to INValid, while a configured one
  // (ubb *SERVICES) stays listed like the platform's IDLESRVC
  void sync_service_listing(size_t service);

  size_t find_queue(const std::string &rqaddr);
  size_t make_queue(const std::string &rqaddr);

  size_t find_group(uint16_t grpno);
  // true when a server of the given group index is a domain gateway
  // (the group owns no resource manager; transactions pass through)
  bool is_gateway_group(size_t group_idx);
  size_t make_group(uint16_t grpno, const std::string &srvgrp,
                    const std::string &openinfo, const std::string &closeinfo,
                    const std::string &tmsname);
  group &group_by_id(uint16_t grpno) {
    auto idx = find_group(grpno);
    if (idx == badoff) {
      throw std::logic_error("Group not found");
    }
    return groups().at(idx);
  }

  size_t group_index(const std::string_view &srvgrp);
  size_t server_index(uint16_t srvid, size_t group_idx);

  size_t find_server(uint16_t srvid, uint16_t grpno);
  // Transitions a server's state, keeping the request queue's active
  // server count (TA_SERVERCNT) in sync: only ACTive servers count.
  void set_server_state(size_t idx, state_t s);
  size_t make_server(uint16_t srvid, uint16_t grpno,
                     const std::string &servername, const std::string &clopt,
                     const std::string &rqaddr);

  size_t find_service(const std::string &servicename);
  size_t find_service(const char *servicename);
  size_t find_singleton(const std::string &servicename, size_t queue,
                        size_t server);
  size_t make_service(const std::string &servicename);

  size_t make_accesser(pid_t pid, const char *cltname = nullptr,
                       const char *usrname = nullptr);

  int make_service_rqaddr(size_t server);
  int make_secondary_rqaddr(size_t server);

  fux::ipc::scoped_semlock data_lock() {
    return fux::ipc::scoped_semlock(mem_->mainsem, 0);
  }

  constexpr static size_t badoff = std::numeric_limits<size_t>::max();

  void collect(std::vector<int> &q, std::vector<int> &m, std::vector<int> &s);
  void remove(std::vector<int> &q, std::vector<int> &m, std::vector<int> &s);

  // Checks whether an application is using the bulletin board for ipckey
  // without initializing anything. A leftover segment from a dead
  // application is removed (with a ULOG note) and reported as
  // stale_removed.
  static node_state check_node(uint32_t ipckey);

  // uid that owns the bulletin board segment (the "application
  // administrator" for SECURITY NONE); the in-heap test mib answers
  // the current euid
  uid_t owner_uid();

  // instances the servers table had no room for (MAXSERVERS): tmboot
  // reports them as per-server failures, like the platform
  uint32_t dropped_servers() const { return mem_->dropped_count; }
  const char *dropped_server_name(size_t i) const {
    return mem_->dropped[i].name;
  }
  const char *dropped_server_clopt(size_t i) const {
    return mem_->dropped[i].clopt;
  }

 private:
  size_t find_advertisement(size_t service, size_t queue, size_t server);
  void init_memory();

  fux::cfg::domain cfg_;
  int shmid_ = 0;
  mibmem *mem_;
};

mib &getmib();
// Drops the cached configuration, so the next getmib() re-reads
// TUXCONFIG. tpterm calls this: a process that joins another
// application afterwards must not keep the old bulletin board.
void resetmib();
std::string getubb();

namespace fux::clnt {
// Client-side conversational hooks. The public tpsend/tprecv/tpdiscon
// entry points live in server.cpp and dispatch here outside a
// conversational service context.
int tpconnect(char *svc, char *data, long len, long flags);
int tpsend(int cd, char *data, long len, long flags, long *revent);
int tprecv(int cd, char **data, long *len, long flags, long *revent);
int tpdiscon(int cd);
}  // namespace fux::clnt
namespace fux::tx {
extern uint16_t grpno;
}
