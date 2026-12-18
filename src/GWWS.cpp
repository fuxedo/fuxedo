// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

// GWWS - the SALT-style web services gateway. Inbound: HTTP requests
// become tpcalls per the instance's SALTDEPLOY REST section. Outbound:
// locally advertised service names become HTTP calls to the configured
// endpoint. SOAP bindings are rejected by wsloadcf until that tier
// exists; HTTPS endpoints are recognized and refused with a clear
// message for now (plaintext first, TLS needs configurable
// certificates, not the link pin model).
//
// Known phase-1 gap: replies drain in TPGETANY arrival order, so a
// pipelined burst on one keep-alive connection can answer out of
// order; sequential clients (curl, browsers without pipelining) are
// unaffected. Strict ordering queues on top of per-fd sequence numbers
// when someone needs it.

#include "config.h"

#include <signal.h>
#include <sys/ioctl.h>
#ifdef HAVE_SYS_FILIO_H
#include <sys/filio.h>
#endif
#include <sys/time.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdarg>
#include <atmi.h>
#include <fml32.h>
#include <userlog.h>
#include <xatmi.h>
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <string>

// Solaris names no MSG_NOSIGNAL; SO_NOSIGPIPE is a BSD-only
// alternative, so the flag degrades to 0 elsewhere
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#include "client.h"
#include "dmlink.h"
#include "fux.h"
#include "http.h"
#include "json.h"
#include "jsonfml.h"
#include "mib.h"
#include "misc.h"
#include "saltcfg.h"
#include "servermain.h"

namespace {

fux::link::engine eng;
fux::salt::saltconfig g_cfg;
fux::salt::gwinstance *g_gw = nullptr;
std::unique_ptr<client> g_cl;

void gwws_log(const char *format, ...) {
  char body[1024];
  va_list ap;
  va_start(ap, format);
  vsnprintf(body, sizeof(body), format, ap);
  va_end(ap);
  userlog("GWWS: %s", body);
}

void idle_hook();

std::map<std::string, const fux::salt::rest_oservice *> g_outbound;

struct httpconn {
  fux::http::RequestParser parser;
};

std::map<int, std::unique_ptr<httpconn>> conns;

// one pending tpcall per HTTP request, keyed by call descriptor
struct pending {
  int fd = -1;
};
std::map<int, pending> pendings;

// inbound routing tables built at boot
std::map<std::string, const fux::salt::rest_iservice *> services;

bool send_wire(int fd, const std::string &wire) {
  return eng.send(fd, wire.data(), wire.size());
}

void respond(int fd, int status, const std::string &content_type,
             const std::string &body) {
  fux::http::Response r;
  r.status = status;
  if (!content_type.empty()) {
    r.headers.set("Content-Type", content_type);
  }
  r.headers.set("Connection", "keep-alive");
  r.body = body;
  if (!send_wire(fd, fux::http::encode_response(r))) {
    eng.cut(fd);
  }
}

void respond_error(int fd, int status, const std::string &msg) {
  fux::json::Value v;
  v.type = fux::json::Value::Object;
  v.object.emplace_back("error", fux::json::Value::make_string(msg));
  respond(fd, status, "application/json", fux::json::dump(v));
}

// Builds the service input buffer from an HTTP request per the
// method's declared inputbuffer. Returns nullptr with the HTTP status
// to send when the input cannot be served.
char *build_input(const fux::http::Request &req,
                  const fux::salt::rest_method &m, long &len, long &flags,
                  int &err_status, std::string &err) {
  flags = 0;
  err_status = 400;
  if (m.inputbuffer == "STRING") {
    len = static_cast<long>(req.body.size());
    char *buf = tpalloc(const_cast<char *>("STRING"), nullptr, len + 1);
    if (buf == nullptr) {
      err = "cannot allocate buffer";
      err_status = 500;
      return nullptr;
    }
    std::memcpy(buf, req.body.data(), len);
    buf[len] = '\0';
    return buf;
  }
  if (m.inputbuffer != "FML32") {
    err = "unsupported inputbuffer " + m.inputbuffer;
    return nullptr;
  }

  fux::json::Value v;
  if (req.method == "GET" || req.method == "DELETE") {
    // query parameters become fields; repeated keys become arrays
    v.type = fux::json::Value::Object;
    for (auto &kv : fux::http::parse_query(
             fux::http::split_target(req.target).second)) {
      const fux::json::Value *existing = v.get(kv.first);
      if (existing == nullptr) {
        v.object.emplace_back(kv.first, fux::json::Value::make_string(kv.second));
      } else if (existing->type == fux::json::Value::Array) {
        const_cast<fux::json::Value *>(existing)->array.push_back(
            fux::json::Value::make_string(kv.second));
      } else {
        fux::json::Value first = *existing;
        auto *slot = const_cast<fux::json::Value *>(existing);
        slot->type = fux::json::Value::Array;
        slot->array = {first, fux::json::Value::make_string(kv.second)};
      }
    }
  } else {
    if (req.body.empty()) {
      v.type = fux::json::Value::Object;
    } else if (!fux::json::parse(req.body, v, &err)) {
      return nullptr;
    }
  }

  FBFR32 *f = fux::jsonfml::to_fml32(v, &err);
  if (f == nullptr) {
    return nullptr;
  }
  len = Fsizeof32(f);
  char *buf = tpalloc(const_cast<char *>("FML32"), nullptr, len);
  if (buf == nullptr) {
    err = "cannot allocate buffer";
    err_status = 500;
    Ffree32(f);
    return nullptr;
  }
  std::memcpy(buf, f, len);
  Ffree32(f);
  return buf;
}

void handle_request(int fd, const fux::http::Request &req) {
  auto path = fux::http::split_target(req.target).first;
  if (path.empty() || path[0] != '/') {
    respond_error(fd, 404, "unknown path");
    return;
  }
  auto svc = services.find(path.substr(1));
  if (svc == services.end()) {
    respond_error(fd, 404, "unknown service");
    return;
  }
  const fux::salt::rest_method *method = nullptr;
  for (auto &m : svc->second->methods) {
    if (m.name == req.method) {
      method = &m;
      break;
    }
  }
  if (method == nullptr) {
    fux::http::Response r;
    r.status = 405;
    std::string allow;
    for (auto &m : svc->second->methods) {
      if (!allow.empty()) {
        allow += ", ";
      }
      allow += m.name;
    }
    r.headers.set("Allow", allow);
    r.headers.set("Connection", "keep-alive");
    if (!send_wire(fd, fux::http::encode_response(r))) {
      eng.cut(fd);
    }
    return;
  }

  long len = 0;
  long flags = 0;
  int err_status = 400;
  std::string err;
  char *buf = build_input(req, *method, len, flags, err_status, err);
  if (buf == nullptr) {
    respond_error(fd, err_status, err);
    return;
  }
  int cd = g_cl->tpacall_group(-1, method->service.c_str(), buf, len, flags);
  if (cd == -1) {
    int e = tperrno;
    tpfree(buf);
    if (e == TPENOENT) {
      respond_error(fd, 503, "service " + method->service +
                                 " is not advertised");
    } else {
      respond_error(fd, 502, tpstrerror(e));
    }
    return;
  }
  tpfree(buf);
  pendings[cd] = pending{fd};
}

// Converts a reply buffer to the HTTP body. FML32 becomes JSON,
// everything else is passed as text when it looks like text.
std::string reply_body(char *buf, long len, const char *&content_type) {
  content_type = "application/json";
  if (buf == nullptr || len <= 0) {
    content_type = "text/plain";
    return "";
  }
  char type[8] = {};
  tptypes(buf, type, nullptr);
  if (std::strncmp(type, "FML32", 8) == 0) {
    return fux::json::dump(fux::jsonfml::to_json(reinterpret_cast<FBFR32 *>(buf)));
  }
  content_type = "text/plain";
  // the wire length of a STRING buffer includes its terminator
  if (std::strncmp(type, "STRING", 8) == 0 && len > 0 && buf[len - 1] == '\0') {
    len--;
  }
  return std::string(buf, len);
}

void deliver_reply(int fd, char *buf, long len) {
  int e = tperrno;  // captured before any other ATMI call
  long rcode = tpurcode;
  if (e == 0 || e == TPESVCFAIL) {
    const char *content_type = nullptr;
    std::string body = reply_body(buf, len, content_type);
    if (e == TPESVCFAIL) {
      // application failure: rcode and data travel together so the
      // caller can tell business errors apart from gateway faults
      fux::json::Value v;
      v.type = fux::json::Value::Object;
      v.object.emplace_back("rcode", fux::json::Value::make_long(rcode));
      fux::json::Value data;
      if (fux::json::parse(body, data)) {
        v.object.emplace_back("data", std::move(data));
      }
      respond(fd, 500, "application/json", fux::json::dump(v));
      return;
    }
    respond(fd, 200, content_type, body);
    return;
  }
  int status = 500;
  std::string text;
  if (e == TPETIME) {
    status = 504;
    text = "service timeout";
  } else if (e == TPENOENT || e == TPESVCERR) {
    status = 502;
    text = "service unavailable";
  } else {
    text = tpstrerror(e);
  }
  respond_error(fd, status, text);
}

void drain_replies() {
  while (!pendings.empty()) {
    char *buf = tpalloc(const_cast<char *>("CARRAY"), nullptr, 1024);
    if (buf == nullptr) {
      return;
    }
    int cd = 0;
    long len = 0;
    int rc = g_cl->tpgetrply(&cd, &buf, &len, TPNOBLOCK | TPGETANY);
    if (rc == -1 && tperrno == TPEBLOCK) {
      tpfree(buf);
      return;
    }
    if (rc == -1 && tperrno == TPEPROTO) {
      gwws_log("dropping %zu stale pending descriptors", pendings.size());
      pendings.clear();
      tpfree(buf);
      return;
    }
    auto it = pendings.find(cd);
    int fd = it != pendings.end() ? it->second.fd : -1;
    if (it != pendings.end()) {
      pendings.erase(it);
    }
    if (fd != -1 && conns.find(fd) != conns.end()) {
      deliver_reply(fd, buf, len);
    }
    tpfree(buf);
  }
}

void on_accept(int fd) { conns[fd] = std::make_unique<httpconn>(); }

void on_close(int fd) {
  conns.erase(fd);
  for (auto it = pendings.begin(); it != pendings.end();) {
    if (it->second.fd == fd) {
      it = pendings.erase(it);
    } else {
      it++;
    }
  }
}

void on_data(int fd, const char *data, size_t n) {
  auto it = conns.find(fd);
  if (it == conns.end()) {
    eng.cut(fd);
    return;
  }
  auto &c = *it->second;
  c.parser.feed(data, n);
  fux::http::Request req;
  while (c.parser.next(req)) {
    handle_request(fd, req);
    req = fux::http::Request();
    if (conns.find(fd) == conns.end()) {
      return;  // the handler dropped the connection
    }
  }
  if (c.parser.failed()) {
    respond_error(fd, 400, c.parser.error());
    eng.cut(fd);
  }
}

// --- outbound: local service names become HTTP calls ---

// Minimal blocking HTTP client: one request per connection. Parses
// http:// URLs; https is recognized and refused (configurable
// certificates land with the TLS tier).
int http_call(const fux::salt::rest_oservice &os, const std::string &body,
              fux::http::Response &resp, std::string &err) {
  constexpr int kTimeoutSec = 30;
  std::string url = os.address;
  if (url.compare(0, 7, "http://") != 0) {
    err = "unsupported endpoint scheme (https needs the TLS tier): " + url;
    return -1;
  }
  url = url.substr(7);
  auto slash = url.find('/');
  std::string hostport = slash == std::string::npos ? url : url.substr(0, slash);
  std::string target = slash == std::string::npos ? "/" : url.substr(slash);
  std::string host = hostport;
  uint16_t port = 80;
  auto colon = hostport.rfind(':');
  if (colon != std::string::npos) {
    host = hostport.substr(0, colon);
    port = static_cast<uint16_t>(std::stoul(hostport.substr(colon + 1)));
  }

  addrinfo hints = {};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo *res = nullptr;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) !=
      0) {
    err = "cannot resolve " + host;
    return -1;
  }
  int fd = -1;
  for (auto *ai = res; ai != nullptr; ai = ai->ai_next) {
    fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd == -1) {
      continue;
    }
    // connect under a deadline: nonblocking, then poll for writability
    int one = 1;
    ioctl(fd, static_cast<int>(FIONBIO), &one);
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
      one = 0;
      ioctl(fd, static_cast<int>(FIONBIO), &one);
      break;
    }
    if (errno != EINPROGRESS) {
      close(fd);
      fd = -1;
      continue;
    }
    fd_set wset;
    FD_ZERO(&wset);
    FD_SET(fd, &wset);
    timeval tv{kTimeoutSec, 0};
    if (select(fd + 1, nullptr, &wset, nullptr, &tv) <= 0) {
      close(fd);
      fd = -1;
      continue;
    }
    int soerr = 0;
    socklen_t l = sizeof(soerr);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &l);
    one = 0;
    ioctl(fd, static_cast<int>(FIONBIO), &one);
    if (soerr != 0) {
      close(fd);
      fd = -1;
      continue;
    }
    break;
  }
  freeaddrinfo(res);
  if (fd == -1) {
    err = "cannot connect to " + hostport;
    return -1;
  }
  fux::link::set_socket_options(fd);

  fux::http::Request req;
  req.method = os.method;
  req.target = target;
  req.headers.set("Host", hostport);
  req.headers.set("Connection", "close");
  req.headers.set("Content-Type", os.content_type.empty() ? "application/json"
                                                          : os.content_type);
  req.body = body;
  std::string wire = fux::http::encode_request(req);
  size_t off = 0;
  while (off < wire.size()) {
    ssize_t n = ::send(fd, wire.data() + off, wire.size() - off, MSG_NOSIGNAL);
    if (n <= 0) {
      err = "send failed";
      close(fd);
      return -1;
    }
    off += static_cast<size_t>(n);
  }

  fux::http::ResponseParser parser;
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(kTimeoutSec);
  bool done = false;
  while (!done) {
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                    deadline - std::chrono::steady_clock::now())
                    .count();
    if (left <= 0) {
      err = "timeout waiting for response";
      close(fd);
      return -1;
    }
    fd_set rset;
    FD_ZERO(&rset);
    FD_SET(fd, &rset);
    timeval tv{static_cast<time_t>(left / 1000),
               static_cast<suseconds_t>((left % 1000) * 1000)};
    int ready = select(fd + 1, &rset, nullptr, nullptr, &tv);
    if (ready == -1 && errno == EINTR) {
      continue;
    }
    if (ready <= 0) {
      err = "timeout waiting for response";
      close(fd);
      return -1;
    }
    char buf[16384];
    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n > 0) {
      parser.feed(buf, static_cast<size_t>(n));
      if (parser.next(resp)) {
        done = true;
      }
      if (parser.failed()) {
        err = "bad response: " + parser.error();
        close(fd);
        return -1;
      }
      continue;
    }
    if (n == -1 && errno == EINTR) {
      continue;
    }
    parser.eof();
    if (!parser.next(resp)) {
      err = "connection closed without a complete response";
      close(fd);
      return -1;
    }
    done = true;
  }
  close(fd);
  return 0;
}

void outbound_service(TPSVCINFO *info) {
  auto it = g_outbound.find(info->name);
  if (it == g_outbound.end()) {
    tpreturn(TPFAIL, 0, nullptr, 0, 0);
  }
  auto &os = *it->second;

  std::string body;
  if (os.outputbuffer == "STRING") {
    body.assign(info->data, info->len > 0 ? info->len : 0);
  } else {
    body = fux::json::dump(fux::jsonfml::to_json(
        reinterpret_cast<FBFR32 *>(info->data)));
  }

  fux::http::Response resp;
  std::string err;
  if (http_call(os, body, resp, err) == -1) {
    gwws_log("outbound %s failed: %s", info->name, err.c_str());
    tpreturn(TPFAIL, 0, nullptr, 0, 0);
  }
  if (resp.status >= 400) {
    tpreturn(TPFAIL, resp.status, nullptr, 0, 0);
  }

  char *buf = nullptr;
  long len = 0;
  if (os.outputbuffer == "STRING") {
    len = static_cast<long>(resp.body.size());
    buf = tpalloc(const_cast<char *>("STRING"), nullptr, len + 1);
    if (buf != nullptr) {
      std::memcpy(buf, resp.body.data(), len);
      buf[len] = '\0';
    }
  } else {
    std::string conv_err;
    FBFR32 *f = nullptr;
    fux::json::Value v;
    if (fux::json::parse(resp.body, v) &&
        (f = fux::jsonfml::to_fml32(v, &conv_err)) != nullptr) {
      len = Fsizeof32(f);
      buf = tpalloc(const_cast<char *>("FML32"), nullptr, len);
      if (buf != nullptr) {
        std::memcpy(buf, f, len);
      }
      Ffree32(f);
    }
  }
  if (buf == nullptr) {
    tpreturn(TPFAIL, 0, nullptr, 0, 0);
  }
  tpreturn(TPSUCCESS, 0, buf, len, 0);
}

int gwws_svrinit(int argc, char **argv) {
  std::string instance;
  for (int i = 0; i < argc; i++) {
    if (std::strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
      instance = argv[++i];
    }
  }
  if (instance.empty()) {
    gwws_log("no gateway instance, use CLOPT=\"-A -- -i <instance>\"");
    return -1;
  }
  auto cfgpath = fux::util::getenv("SALTCONFIG", "");
  if (cfgpath.empty()) {
    gwws_log("SALTCONFIG environment variable not set");
    return -1;
  }
  try {
    g_cfg = fux::salt::load_file(cfgpath);
  } catch (const std::exception &e) {
    gwws_log("cannot load %s: %s", cfgpath.c_str(), e.what());
    return -1;
  }
  for (auto &gw : g_cfg.instances) {
    if (gw.id == instance) {
      g_gw = &gw;
    }
  }
  if (g_gw == nullptr) {
    gwws_log("GWInstance %s not found in %s", instance.c_str(),
             cfgpath.c_str());
    return -1;
  }

  g_cl = std::make_unique<client>(getmib());
  eng.on_accept = on_accept;
  eng.on_close = on_close;
  eng.on_data = on_data;

  if (g_gw->has_inbound) {
    for (auto &svc : g_gw->inbound.services) {
      services[svc.name] = &svc;
    }
    if (!g_gw->inbound.http.empty()) {
      std::string host = g_gw->inbound.http.substr(0, g_gw->inbound.http.rfind(':'));
      auto port = static_cast<uint16_t>(std::stoul(
          g_gw->inbound.http.substr(g_gw->inbound.http.rfind(':') + 1)));
      if (eng.listen(host, port, /*stream=*/true) == -1) {
        gwws_log("cannot listen on %s", g_gw->inbound.http.c_str());
        return -1;
      }
      gwws_log("listening on %s", g_gw->inbound.http.c_str());
    }
    if (!g_gw->inbound.https.empty()) {
      gwws_log("https endpoint %s ignored: the TLS tier is not here yet",
               g_gw->inbound.https.c_str());
    }
  }

  if (g_gw->has_outbound) {
    for (auto &svc : g_gw->outbound.services) {
      g_outbound[svc.name] = &svc;
      if (tpadvertise(const_cast<char *>(svc.name.c_str()),
                      outbound_service) == -1) {
        gwws_log("cannot advertise %s", svc.name.c_str());
        return -1;
      }
    }
  }

  // idle drive: a periodic timer interrupts the dispatch receive so
  // socket events and queued replies keep flowing, same as WSL/JSL
  struct sigaction sa = {};
  sa.sa_handler = +[](int) {};
  sigemptyset(&sa.sa_mask);
  sigaction(SIGALRM, &sa, nullptr);
  struct itimerval it = {};
  it.it_interval = timeval{0, 50000};
  it.it_value = timeval{0, 50000};
  setitimer(ITIMER_REAL, &it, nullptr);
  fux::poll_hook = idle_hook;
  return 0;
}

void gwws_svrdone() {
  fux::poll_hook = nullptr;
  struct itimerval it = {};
  setitimer(ITIMER_REAL, &it, nullptr);
}

void idle_hook() {
  drain_replies();
  timeval tv{0, 0};
  eng.poll(&tv);
  drain_replies();
}

struct tmdsptchtbl_t dispatch[] = {{nullptr, nullptr, nullptr, 0, 0, nullptr}};
struct tmsvrargs_t args =
    fuxedo_server_args(nullptr, dispatch, false, gwws_svrinit, gwws_svrdone);
struct tmsvrargs_t *get_args() { return &args; }

}  // namespace

extern "C" int _GWWS_main(int argc, char **argv) {
  _tmbuilt_with_thread_option = 0;
  return _tmstartserver(argc, argv, get_args());
}
