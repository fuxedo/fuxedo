// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#pragma once
// Domain/workstation link frames as one FML32 envelope: every frame
// parameter is a field and the user buffer rides as its exported wire
// image in a carray field, so the whole protocol speaks the single
// serializer tpimport/tpexport already dogfood (64-bit longs on). The
// frame bytes are the platform DER wrapper around the envelope, which
// makes frames big-endian by construction and inspectable with
// ud32/Fprint32. Field ids are compiled in; no field tables anywhere.

#include <cstdint>
#include <string>
#include <vector>

namespace fux::envl {

// id packing follows the platform: type in bits 25-31
constexpr long mk(long type, long num) { return (type << 25) | num; }

constexpr long F_TYPE = mk(1, 1);         // frame type (dmlink.h enum)
constexpr long F_CD = mk(1, 2);           // call descriptor / corrid
constexpr long F_RVAL = mk(1, 3);         // reply: tp return value
constexpr long F_RCODE = mk(1, 4);        // reply: tpurcode
constexpr long F_ERRDETAIL = mk(1, 5);    // reply: tperrordetail
constexpr long F_FLAGS = mk(1, 6);        // call flags
constexpr long F_TXOP = mk(1, 7);         // transaction control op
constexpr long F_SERVICE = mk(5, 1);      // request: service name
constexpr long F_ACCESSPOINT = mk(5, 2);  // hello: access point id
constexpr long F_SERVICES = mk(5, 3);     // services: advertised names
constexpr long F_PAYLOAD_TYPE = mk(5, 4);    // payload buffer type
constexpr long F_PAYLOAD_SUBTYPE = mk(5, 5);  // payload buffer subtype
constexpr long F_SCANUNIT = mk(1, 8);   // login ack: scanunit ms
constexpr long F_UNITS = mk(1, 9);        // login ack: units flag
constexpr long F_TXTIMEOUT = mk(1, 10);   // txctl: begin timeout
constexpr long F_CLTNAME = mk(5, 6);      // login: client name
constexpr long F_USRNAME = mk(5, 7);      // login: user name
constexpr long F_GRPNAME = mk(5, 8);      // login: group name
constexpr long F_PASSWD = mk(5, 9);       // login: password
constexpr long F_XID = mk(6, 1);          // transaction control: xid
constexpr long F_PAYLOAD = mk(6, 2);      // exported buffer image

struct message {
  long type = 0;
  long cd = 0;
  long rval = 0;
  long rcode = 0;
  long errdetail = 0;
  long flags = 0;
  long txop = 0;
  std::string service;
  std::string accesspoint;
  std::vector<std::string> services;
  std::string cltname;
  std::string usrname;
  std::string grpname;
  std::string passwd;
  long scanunit = 0;
  long units = 0;
  long txtimeout = 0;
  std::string payload_type;
  std::string payload_subtype;
  std::string xid;  // binary xid, size-carried
  bool has_payload = false;
  std::vector<char> payload;  // the exported wire image of the buffer
};

// DER-encode the envelope; the output is one link frame's payload
bool encode(const message &m, std::vector<char> &out);

// parse a frame payload produced by encode; fields absent on the wire
// keep their defaults (older fuxedo links may omit newer fields)
bool decode(const char *data, size_t len, message &m);

}  // namespace fux::envl
