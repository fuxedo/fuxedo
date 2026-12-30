// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <algorithm>
#include <clara.hpp>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "compat.h"

#include "bootctl.h"

#include <sys/wait.h>
#include <unistd.h>
#include <cstdlib>

#include "cfg.h"
#include "compat.h"

#include "bootctl.h"
#include "fux.h"
#include "mib.h"
#include "misc.h"
#include <userlog.h>


// fork+exec one server; the caller reports and waits. Returns the pid,
// 0 when the entry was skipped as a duplicate.
static pid_t spawn(mib &m, server &srv, const std::vector<std::string> &clopt,
                   bool no, bool d1, bool quiet) {
  std::vector<const char *> argv;
  argv.push_back(srv.servername);
  argv.push_back("-g");
  auto grpno = std::to_string(srv.grpno);
  argv.push_back(grpno.c_str());
  argv.push_back("-i");
  auto srvid = std::to_string(srv.srvid);
  argv.push_back(srvid.c_str());
  for (auto &tok : clopt) {
    argv.push_back(tok.c_str());
  }

  if (!quiet) {
    // boot status goes to stderr, like the platform: parsers merge
    // the streams, and interleaved stdout stays clean
    if (d1) {
      std::cerr << "exec " << join(argv, " ") << " :" << std::endl;
    } else {
      std::cerr << "exec " << srv.servername << " " << srv.clopt << " :"
                << std::endl;
    }
  }
  if (no) {
    return 0;
  }

  pid_t pid = -1;
  {
    // the duplicate check, the spawn and the pid publish are one atomic
    // step against the BBL respawn path and the server's own
    // registration; the child never unwinds this scope (exec or exit),
    // so the lock destructor runs only in the parent
    auto lock = m.data_lock();
    if (srv.pid != 0 && alive(srv.pid)) {
      std::cerr << "\tCMDTUX_CAT:821: INFO: Duplicate server." << std::endl;
      return 0;
    }

    srv.state = state_t::INActive;
    pid = fork();
    if (pid == 0) {
      argv.push_back(nullptr);

      // servers run with APPDIR as the working directory, like the
      // platform: relative paths in services (and the stdout/stderr
      // capture files below) resolve there; APPDIR may be a colon
      // search list, the first component is the working directory
      auto cwd = fux::compat::first_appdir(m.mach().appdir);
      if (!cwd.empty() && chdir(cwd.c_str()) == -1) {
        exit(-1);
      }
      if (freopen("/dev/null", "r", stdin) == nullptr ||
          freopen("stdout", "a", stdout) == nullptr ||
          freopen("stderr", "a", stderr) == nullptr) {
        exit(-1);
      }

      if (execvp(srv.servername, (char *const *)&argv[0]) == -1) {
        exit(-1);
      }
    } else if (pid > 0) {
      srv.pid = pid;
    }
  }
  return pid;
}

// a booted server is done when it registers ACTive or its process dies
static bool boot_finished(server &srv, pid_t pid) {
  if (srv.state == state_t::ACTive) {
    return true;
  }
  if (int n = waitpid(pid, nullptr, WNOHANG); n == pid || n == -1) {
    return true;
  }
  return false;
}

static bool boot_ok(pid_t pid) { return alive(pid); }

// DEPENDSON tokens are comma-separated: "GRP.SRV", "SRV" (same group),
// or a bare group name meaning every autostart server of that group.
// Resolves to indices in the servers table; unknown or MIN=0 targets
// resolve to nothing (they can never become ACTive, so they must not
// block anything).
static std::vector<size_t> dep_indices(mib &m, server &srv) {
  std::vector<size_t> out;
  std::string deps = srv.dependson;
  auto groups = m.groups();
  auto servers = m.servers();
  size_t pos = 0;
  while (pos <= deps.size()) {
    auto comma = deps.find(',', pos);
    auto tok = deps.substr(pos, comma == std::string::npos
                                    ? std::string::npos
                                    : comma - pos);
    pos = comma == std::string::npos ? deps.size() + 1 : comma + 1;
    auto b = tok.find_first_not_of(" \t");
    auto e = tok.find_last_not_of(" \t");
    if (b == std::string::npos) {
      continue;
    }
    tok = tok.substr(b, e - b + 1);

    std::string grpname, srvname;
    auto dot = tok.find('.');
    if (dot != std::string::npos) {
      grpname = tok.substr(0, dot);
      srvname = tok.substr(dot + 1);
    } else {
      srvname = tok;
    }

    for (size_t i = 0; i < servers->len; i++) {
      auto &cand = servers[i];
      if (!cand.autostart) {
        continue;
      }
      auto &cg = groups.at(cand.group_idx);
      if (dot != std::string::npos) {
        if (cg.srvgrp != grpname || srvname != cand.servername) {
          continue;
        }
      } else {
        // bare token: a server of the same group, or a whole group
        bool same_group_server = cand.group_idx == srv.group_idx &&
                                 srvname == cand.servername;
        bool whole_group = srvname == cg.srvgrp;
        if (!same_group_server && !whole_group) {
          continue;
        }
      }
      out.push_back(i);
    }
  }
  return out;
}

// Returns false and names a blocker while a dependency is configured
// to boot but not ACTive yet.
static bool deps_active(mib &m, server &srv, std::string *blocker) {
  auto servers = m.servers();
  auto groups = m.groups();
  for (auto i : dep_indices(m, srv)) {
    auto &cand = servers[i];
    if (cand.state != state_t::ACTive) {
      if (blocker != nullptr) {
        *blocker =
            std::string(groups.at(cand.group_idx).srvgrp) + "." +
            cand.servername;
      }
      return false;
    }
  }
  return true;
}

extern "C" int _tmboot_main(int argc, char *argv[]) {
  bool show_help = false;
  bool yes = false;
  bool no = false;
  bool quiet = false;
  bool check = false;
  std::string dlevel;
  std::string grpname;
  std::string tmsgrpname;
  std::string srvname;
  std::string lmid;
  int srvid = -1;
  bool admin_only = false;
  bool tms_only = false;
  bool nowait = false;
  long parallel = -1;
  long noop_seq = 0;
  long noop_minsrvs = 0;
  long noop_timeout = 0;
  std::string errcmd;
  std::string noop_envlabel;

  auto parser =
      clara::Help(show_help) |
      clara::Opt(yes)["-y"]("answer Yes to all questions") |
      clara::Opt(no)["-n"](
          "the execution sequence is printed, but not performed") |
      clara::Opt(quiet)["-q"]("suppress the per-server boot messages") |
      clara::Opt(check)["-c"](
          "print the IPC resources the configuration needs, do not boot") |
      clara::Opt(admin_only)["-A"](
          "boot only administrative servers (BBL, GWADM, DMADM)") |
      clara::Opt(tms_only)["-S"]("boot only the TMS servers") |
      clara::Opt(tmsgrpname, "grpname")["-T"](
          "boot only the TMS servers of the named group") |
      clara::Opt(errcmd, "errcmd")["-e"](
          "command to run when a server fails to boot") |
      clara::Opt(noop_seq, "sequence")["-o"](
          "boot sequence number (accepted for compatibility; ignored)") |
      clara::Opt(noop_minsrvs, "minsrvs")["-m"](
          "minimum servers to boot (accepted for compatibility; ignored)") |
      clara::Opt(noop_timeout, "timeout")["-t"](
          "boot timeout (accepted for compatibility; ignored)") |
      clara::Opt(noop_envlabel, "envlabel")["-E"](
          "environment label (accepted for compatibility; ignored)") |
      clara::Opt(nowait)["-w"](
          "boot without waiting for servers to complete initialization") |
      clara::Opt(parallel, "num")["-p"](
          "boot up to num servers in parallel (0 means 32)") |
      clara::Opt(dlevel, "debug level")["-d"](
          "causes command line options to be printed on the standard output") |
      clara::Opt(srvid, "srvid")["-i"]("server's SRVID in TUXCONFIG") |
      clara::Opt(grpname, "grpname")["-g"]("server's SRVGRP in TUXCONFIG") |
      clara::Opt(srvname, "aout")["-s"]("boot only servers named aout") |
      clara::Opt(lmid, "lmid")["-l"]("boot only on the named LMID");

  auto result = parser.parse(clara::Args(argc, argv));
  if (!result) {
    std::cerr << parser;
    return -1;
  }
  if (show_help) {
    std::cout << parser;
    return 0;
  }
  if (check) {
    try {
      fux::cfg::tables tables;
      getconfig(&tables);
      fux::cfg::print_sizing(std::cout, tables);
      return 0;
    } catch (const std::exception &e) {
      std::cerr << "tmboot: " << e.what() << std::endl;
      return -1;
    }
  }
  if (nowait && parallel != -1) {
    std::cerr << "tmboot: -w cannot be combined with -p" << std::endl;
    return -1;
  }
  bool d1 = !dlevel.empty() && dlevel != "0";

  try {
    mib &m = getmib();

    if (!lmid.empty() && lmid != m.mach().lmid) {
      std::cerr << "lmid " << lmid << " not defined in this configuration"
                << std::endl;
      return -1;
    }

    m.validate();

    // The machine ENVFILE exports variables into booted servers (VAR=VALUE
    // lines); TUXDIR/TUXCONFIG/APPDIR from the configuration always win.
    // PATH and LD_LIBRARY_PATH found here replace the inherited values
    // before the platform prefix below is applied.
    if (m.mach().envfile[0] != '\0' &&
        !fux::apply_envfile(m.mach().envfile, true)) {
      std::cerr << "tmboot: cannot open ENVFILE " << m.mach().envfile
                << std::endl;
      return -1;
    }

    std::ostringstream path;
    path << m.mach().tuxdir << "/bin:";
    path << m.mach().appdir << ":";
    path << std::getenv("PATH");

    setenv("PATH", path.str().c_str(), 1);

    auto servers = m.servers();
    fux::bootctl::group_filters groups;
    if (!fux::bootctl::resolve_groups(m, grpname, tmsgrpname, groups)) {
      return -1;
    }
    size_t grpfilter = groups.grpfilter;
    size_t tmsgrpfilter = groups.tmsgrpfilter;

    // candidates in configuration order
    std::vector<size_t> candidates;
    for (size_t i = 0; i < servers->len; i++) {
      auto &srv = servers[i];
      if (!srv.autostart) {
        continue;
      }
      if (admin_only && !fux::bootctl::is_admin(srv)) {
        continue;
      }
      if (tms_only && !fux::bootctl::is_tms(srv)) {
        continue;
      }
      if (tmsgrpfilter != mib::badoff &&
          (srv.group_idx != tmsgrpfilter || !fux::bootctl::is_tms(srv))) {
        continue;
      }
      if (srvid != -1 && srv.srvid != srvid) {
        continue;
      }
      if (grpfilter != mib::badoff && srv.group_idx != grpfilter) {
        continue;
      }
      if (!srvname.empty() && srvname != srv.servername) {
        continue;
      }
      candidates.push_back(i);
    }

    // boot plan: administrative servers first, then TMS, then servers
    // with a SEQUENCE low to high, then the rest in configuration
    // order. A filtered boot (-i/-s/-g) keeps configuration order and
    // ignores DEPENDSON, like the platform.
    bool filtered = srvid != -1 || !srvname.empty() ||
                    grpfilter != mib::badoff || tmsgrpfilter != mib::badoff;
    std::vector<size_t> plan;
    if (filtered) {
      plan = candidates;
    } else {
      auto rank = [&](size_t i) {
        auto &srv = servers[i];
        if (fux::bootctl::is_admin(srv)) {
          return 0;
        }
        if (fux::bootctl::is_tms(srv)) {
          return 1;
        }
        return srv.sequence != 0 ? 2 : 3;
      };
      plan = candidates;
      std::stable_sort(plan.begin(), plan.end(), [&](size_t a, size_t b) {
        auto ra = rank(a), rb = rank(b);
        if (ra != rb) {
          return ra < rb;
        }
        if (ra == 2) {
          return servers[a].sequence < servers[b].sequence;
        }
        return false;
      });

      // DEPENDSON takes priority over SEQUENCE and file order: move
      // every dependency ahead of its dependents, keeping the base
      // order otherwise (Kahn with base-order tie-breaking)
      std::vector<size_t> topo;
      std::vector<bool> placed(servers->len, false);
      std::vector<std::vector<size_t>> needs(servers->len);
      for (auto i : plan) {
        for (auto d : dep_indices(m, servers[i])) {
          needs[i].push_back(d);
        }
      }
      while (topo.size() < plan.size()) {
        bool progress = false;
        for (auto i : plan) {
          if (placed[i]) {
            continue;
          }
          bool ready = true;
          for (auto d : needs[i]) {
            if (!placed[d] && std::find(plan.begin(), plan.end(), d) !=
                                  plan.end()) {
              ready = false;
              break;
            }
          }
          if (ready) {
            topo.push_back(i);
            placed[i] = true;
            progress = true;
          }
        }
        if (!progress) {
          // a dependency cycle: keep the base order for the rest
          for (auto i : plan) {
            if (!placed[i]) {
              topo.push_back(i);
              placed[i] = true;
            }
          }
        }
      }
      plan = topo;
    }

    // slots: 1 by default (each server reaches ACTive before the next
    // starts), num with -p, unlimited with -w (spawn and move on)
    size_t slots = 1;
    if (parallel != -1) {
      slots = parallel == 0 ? 32 : parallel;
      if (slots > 1024) {
        slots = 1024;
      }
    }
    if (nowait) {
      slots = SIZE_MAX;
    }

    if (!no && !quiet) {
      if (const char *cfg = std::getenv("TUXCONFIG")) {
        std::cerr << "Booting all admin and server processes in " << cfg
                  << std::endl;
      }
    }

    bool any_failed = false;
    bool said_admin = false;
    bool said_servers = false;
    size_t started = 0;
    std::vector<bool> pending(plan.size(), true);
    std::vector<bool> skipped(plan.size(), false);
    std::vector<std::pair<size_t, pid_t>> inflight;  // plan pos, pid
    size_t remaining = plan.size();

    auto report_done = [&](size_t pos, pid_t pid) {
      auto &srv = servers[plan[pos]];
      if (boot_ok(pid)) {
        started++;
        if (quiet) {
          return;
        }
        if (slots > 1 && !nowait) {
          std::cerr << srv.servername << " process id=" << srv.pid
                    << " ... Started." << std::endl;
        } else {
          std::cerr << "\tprocess id=" << srv.pid << " ... Started."
                    << std::endl;
        }
      } else {
        // clear only if the slot still names the child that died: the
        // BBL may have respawned it while tmboot was waiting
        auto lock = m.data_lock();
        if (srv.pid == pid && !alive(pid)) {
          srv.pid = 0;
        }
        any_failed = true;
        std::cerr << "\tCMDTUX_CAT:1685: ERROR: server initialization failed"
                  << std::endl;
        // a failed server holds back its dependents: ask once, the
        // platform's -y does not answer this prompt
        if (!nowait) {
          bool has_dependents = false;
          for (size_t j = 0; j < plan.size(); j++) {
            if (!pending[j] || j == pos) {
              continue;
            }
            std::string blocker;
            auto &cand = servers[plan[j]];
            if (cand.dependson[0] != '\0' &&
                !deps_active(m, cand, &blocker) &&
                blocker == std::string(m.groups().at(srv.group_idx).srvgrp) +
                               "." + srv.servername) {
              has_dependents = true;
              break;
            }
          }
          if (has_dependents) {
            std::cerr << "tmboot: server " << srv.servername
                      << " failed to boot; boot dependent servers anyway? "
                         "(y/n) "
                      << std::flush;
            std::string ans;
            std::getline(std::cin, ans);
            if (ans != "y" && ans != "Y") {
              // skip the dependents, transitively: anything waiting on
              // a skipped or failed server never starts either
              bool changed = true;
              while (changed) {
                changed = false;
                for (size_t j = 0; j < plan.size(); j++) {
                  if (!pending[j] || skipped[j]) {
                    continue;
                  }
                  auto &cand = servers[plan[j]];
                  if (cand.dependson[0] == '\0') {
                    continue;
                  }
                  std::string blocker;
                  if (!deps_active(m, cand, &blocker)) {
                    // blocker names group.server; find that server and
                    // check whether it failed or was skipped
                    for (size_t k = 0; k < plan.size(); k++) {
                      auto &dep = servers[plan[k]];
                      auto &dg = m.groups().at(dep.group_idx);
                      if (std::string(dg.srvgrp) + "." + dep.servername ==
                              blocker &&
                          (dep.pid == 0 && dep.state != state_t::ACTive)) {
                        skipped[j] = true;
                        pending[j] = false;
                        remaining--;
                        changed = true;
                        break;
                      }
                    }
                  }
                }
              }
            }
          }
        }
      }
    };

    while (remaining > 0) {
      bool spawned = false;
      for (size_t pos = 0; pos < plan.size(); pos++) {
        if (!pending[pos]) {
          continue;
        }
        if (inflight.size() >= slots) {
          break;
        }
        auto &srv = servers[plan[pos]];
        // administrative servers boot alone: everything else waits
        // for a live BBL, and an admin never shares a boot slot
        if (!inflight.empty() &&
            (fux::bootctl::is_admin(srv) ||
             fux::bootctl::is_admin(servers[plan[inflight.front().first]]))) {
          break;
        }
        if (!filtered && srv.dependson[0] != '\0') {
          std::string blocker;
          if (!deps_active(m, srv, &blocker)) {
            if (nowait) {
              std::cerr << "tmboot: WARNING: "
                        << m.groups().at(srv.group_idx).srvgrp << "."
                        << srv.servername << " depends on " << blocker
                        << " which is not started" << std::endl;
              userlog("WARNING: %s.%s depends on %s which is not started",
                      m.groups().at(srv.group_idx).srvgrp, srv.servername,
                      blocker.c_str());
            } else {
              continue;  // wait for the dependency
            }
          }
        }
        if (!quiet) {
          if (!no && !said_admin && fux::bootctl::is_admin(srv)) {
            std::cerr << "Booting admin processes ..." << std::endl;
            said_admin = true;
          }
          if (!no && !said_servers && !fux::bootctl::is_admin(srv)) {
            std::cerr << "Booting server processes ..." << std::endl;
            said_servers = true;
          }
        }
        pending[pos] = false;
        remaining--;
        auto pid = spawn(m, srv, split_clopt(srv.clopt), no, d1, quiet);
        spawned = true;
        if (no || pid == 0) {
          continue;  // -n printout or a duplicate: nothing to wait for
        }
        if (nowait) {
          if (!quiet) {
            std::cerr << "\tprocess id=" << pid << " ... Started."
                      << std::endl;
          }
          continue;
        }
        inflight.emplace_back(pos, pid);
      }

      if (inflight.empty()) {
        if (remaining > 0 && !spawned) {
          // nothing runnable and nothing in flight: the rest wait on
          // servers that will never be ACTive (failed or skipped)
          for (size_t pos = 0; pos < plan.size(); pos++) {
            if (!pending[pos]) {
              continue;
            }
            auto &srv = servers[plan[pos]];
            std::string blocker;
            if (srv.dependson[0] != '\0' &&
                !deps_active(m, srv, &blocker)) {
              userlog("WARNING: %s.%s depends on %s which is not started",
                      m.groups().at(srv.group_idx).srvgrp, srv.servername,
                      blocker.c_str());
            }
            pending[pos] = false;
            remaining--;
            auto pid = spawn(m, srv, split_clopt(srv.clopt), no, d1, quiet);
            if (!no && pid > 0) {
              inflight.emplace_back(pos, pid);
            }
          }
          if (inflight.empty()) {
            break;
          }
        } else {
          break;
        }
      }

      // with work still pending, wait for at least one completion
      // (a slot frees, a dependency turns ACTive, or an admin server
      // finishes); drain fully when the plan is dispatched
      size_t want =
          remaining > 0 && !inflight.empty() ? inflight.size() - 1 : 0;
      while (!inflight.empty() && inflight.size() > want) {
        bool reaped = false;
        for (size_t k = 0; k < inflight.size(); k++) {
          auto [pos, pid] = inflight[k];
          auto &srv = servers[plan[pos]];
          if (boot_finished(srv, pid)) {
            report_done(pos, pid);
            inflight.erase(inflight.begin() + k);
            k--;
            reaped = true;
          }
        }
        if (!reaped) {
          struct timespec req = {0, 100000000};
          if (nanosleep(&req, nullptr) == -1) {
            throw std::system_error(errno, std::system_category());
          }
        }
      }
    }

    // instances the servers table had no room for are reported as
    // per-server failures, like the platform (pinned on 12.2.2:
    // "exec NAME -CLOPT :" + the 1685 row, and the command exits 1)
    bool dropped_overflow = m.dropped_servers() > 0;
    if (!quiet) {
      size_t shown = std::min<size_t>(m.dropped_servers(), 8);
      for (size_t i = 0; i < shown; i++) {
        std::cerr << "exec " << m.dropped_server_name(i) << " "
                  << m.dropped_server_clopt(i) << " :" << std::endl;
        std::cerr << "\tCMDTUX_CAT:1685: ERROR: server initialization failed"
                  << std::endl;
      }
    }

    if (!no && !quiet) {
      std::cerr << started << " process" << (started == 1 ? "" : "es")
                << " started." << std::endl;
    }

    // 22.x tmboot exits non-zero when any server initialization failed;
    // 12.x exits 0 either way; an overflowing MAXSERVERS exits 1 on
    // both (the dropped instances count as failed boots)
    if (fux::compat::is221 && any_failed) {
      if (!errcmd.empty()) {
        if (system(errcmd.c_str()) == -1) {
        }
      }
      return 1;
    }
    if (dropped_overflow) {
      return 1;
    }
    if (!fux::compat::is221 && any_failed && !errcmd.empty()) {
      if (system(errcmd.c_str()) == -1) {
      }
    }
  } catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    return -1;
  }

  return 0;
}
