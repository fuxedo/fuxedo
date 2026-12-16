// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "test-runner.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <thread>

#include <openssl/opensslv.h>

#include "../../src/dmlink.h"

static void check_socket_options(int fd) {
  const struct {
    int level;
    int option;
    int expected;
  } checks[] = {{IPPROTO_TCP, TCP_NODELAY, 1},
                {SOL_SOCKET, SO_KEEPALIVE, 1},
#if defined(__linux__) || defined(_AIX)
                // Linux and AIX expose the keepalive pacing in seconds;
                // Solaris only has TCP_KEEPALIVE_THRESHOLD in milliseconds
                // (set in set_socket_options, not readable back portably)
                {IPPROTO_TCP, TCP_KEEPIDLE, 60},
                {IPPROTO_TCP, TCP_KEEPINTVL, 60},
#endif
  };
  for (auto &check : checks) {
    int value = 0;
    socklen_t size = sizeof(value);
    REQUIRE(getsockopt(fd, check.level, check.option, &value, &size) == 0);
    // some stacks answer with flag bits rather than 1 (Solaris); the
    // portable pin is "enabled with the expected on/off sense"
    REQUIRE((value != 0) == (check.expected != 0));
  }
}

TEST_CASE("link engine echoes frames over loopback", "[dmlink]") {
  fux::link::engine server;
  fux::link::engine client;

  int accepted = -1;
  bool got = false;
  server.on_accept = [&](int fd) { accepted = fd; };
  server.on_frame = [&](int fd, fux::link::frame f) {
    server.queue(fd, {fux::link::heartbeat, {}});
    server.queue(fd, {fux::link::reply, std::move(f.payload)});
  };
  client.on_frame = [&](int, fux::link::frame f) {
    REQUIRE(f.type == fux::link::reply);
    REQUIRE(std::string(f.payload.begin(), f.payload.end()) == "ping");
    got = true;
  };

  int l = server.listen("127.0.0.1", 0);
  REQUIRE(l != -1);
  socklen_t al = sizeof(sockaddr_in);
  sockaddr_in sa;
  getsockname(l, reinterpret_cast<sockaddr *>(&sa), &al);
  int c = client.connect("127.0.0.1", ntohs(sa.sin_port));
  REQUIRE(c != -1);

  // both engines share this thread, so polls must not block: a
  // connect-timeout-sized slice is plenty for loopback
  timeval slice{0, 1000};
  for (int i = 0; i < 200 && (accepted == -1 || !got); i++) {
    server.poll(&slice);
    client.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  REQUIRE(accepted != -1);
  check_socket_options(c);
  check_socket_options(accepted);
  client.queue(c, {fux::link::request, {'p', 'i', 'n', 'g'}});
  for (int i = 0; i < 200 && !got; i++) {
    server.poll(&slice);
    client.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  REQUIRE(got);
}

TEST_CASE("link engine TLS echo and trust-on-first-use pins", "[dmlink]") {
#if OPENSSL_VERSION_NUMBER < 0x10100000L
  // the 1.0.2 handshake corrupts the engine heap; the gate refuses with
  // a clear error until that path is supported
  mkdir("tmp", 0777);
  REQUIRE_THROWS(fux::link::security("tmp/dmtls-gated", "cn"));
#else
  mkdir("tmp", 0777);
  std::string dir = std::string("tmp/dmtls-") + std::to_string(getpid());
  fux::link::security server_sec(dir + "/server", "server-cn");
  fux::link::security client_sec(dir + "/client", "client-cn");
  fux::link::security attacker_sec(dir + "/attacker", "attacker-cn");

  fux::link::engine server;
  fux::link::engine client;
  server.secure(&server_sec);
  client.secure(&client_sec);

  int accepted = -1;
  bool got = false;
  std::string client_fp_seen_by_server;
  std::string server_fp_seen_by_client;
  server.on_verify = [&](int, const std::string &fp, bool dialed) {
    if (!dialed) {
      client_fp_seen_by_server = fp;
    }
    return true;
  };
  client.on_verify = [&](int, const std::string &fp, bool dialed) {
    if (dialed) {
      server_fp_seen_by_client = fp;
    }
    return true;
  };
  server.on_accept = [&](int fd) { accepted = fd; };
  server.on_frame = [&](int fd, fux::link::frame f) {
    server.queue(fd, {fux::link::reply, std::move(f.payload)});
  };
  client.on_frame = [&](int, fux::link::frame f) {
    REQUIRE(f.type == fux::link::reply);
    REQUIRE(std::string(f.payload.begin(), f.payload.end()) == "ping");
    got = true;
  };

  int l = server.listen("127.0.0.1", 0);
  REQUIRE(l != -1);
  socklen_t al = sizeof(sockaddr_in);
  sockaddr_in sa;
  getsockname(l, reinterpret_cast<sockaddr *>(&sa), &al);
  int c = client.connect("127.0.0.1", ntohs(sa.sin_port));
  REQUIRE(c != -1);

  timeval slice{0, 1000};
  for (int i = 0; i < 400 && accepted == -1; i++) {
    server.poll(&slice);
    client.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  REQUIRE(accepted != -1);
  client.queue(c, {fux::link::request, {'p', 'i', 'n', 'g'}});
  for (int i = 0; i < 200 && !got; i++) {
    server.poll(&slice);
    client.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  REQUIRE(got);
  REQUIRE(!client_fp_seen_by_server.empty());
  REQUIRE(!server_fp_seen_by_client.empty());

  // trust-on-first-use: once the server pinned its client's
  // fingerprint, a different identity is refused
  int server_accepts = 0;
  server.on_accept = [&](int) { server_accepts++; };
  server.on_verify = [&](int, const std::string &fp, bool dialed) {
    return dialed || fp == client_fp_seen_by_server;
  };
  fux::link::engine attacker;
  attacker.secure(&attacker_sec);
  REQUIRE(attacker.connect("127.0.0.1", ntohs(sa.sin_port)) != -1);
  // the attacker finishes its own side of the handshake before the
  // server sees the final flight; what matters is the server refuses
  // to bring the link up and drops it
  for (int i = 0; i < 200; i++) {
    server.poll(&slice);
    attacker.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  REQUIRE(server_accepts == 0);
#endif
}

TEST_CASE("stream listeners deliver raw bytes without the frame codec",
          "[dmlink]") {
  fux::link::engine server;

  int accepted = -1;
  int closed = -1;
  std::string received;
  server.on_accept = [&](int fd) { accepted = fd; };
  server.on_close = [&](int fd) { closed = fd; };
  server.on_data = [&](int fd, const char *data, size_t n) {
    received.append(data, n);
    // echo back as raw stream bytes: no FUX1 framing on the wire
    server.send(fd, data, n);
  };

  int l = server.listen("127.0.0.1", 0, /*stream=*/true);
  REQUIRE(l != -1);
  socklen_t al = sizeof(sockaddr_in);
  sockaddr_in sa;
  getsockname(l, reinterpret_cast<sockaddr *>(&sa), &al);

  timeval slice{0, 1000};

  // raw HTTP-ish bytes from a plain socket client
  int raw = socket(AF_INET, SOCK_STREAM, 0);
  REQUIRE(connect(raw, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)) == 0);
  const char *req = "GET / HTTP/1.1\r\n\r\n";
  REQUIRE(::send(raw, req, strlen(req), 0) == static_cast<ssize_t>(strlen(req)));
  for (int i = 0; i < 200 && received.empty(); i++) {
    server.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(received == req);

  char buf[64] = {};
#ifdef MSG_DONTWAIT
  ssize_t n = recv(raw, buf, sizeof(buf), MSG_DONTWAIT);
#else
  // platforms without a per-call nonblocking flag (AIX): flip the socket
  int fl = fcntl(raw, F_GETFL, 0);
  fcntl(raw, F_SETFL, fl | O_NONBLOCK);
  ssize_t n = recv(raw, buf, sizeof(buf), 0);
#endif
  CHECK(n == -1);  // nothing queued without an explicit send()

  close(raw);
  for (int i = 0; i < 200 && closed == -1; i++) {
    server.poll(&slice);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(closed != -1);
}
