#pragma once
// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include <string>
#include <vector>

// SALTDEPLOY configuration model (src/saltcfg.cpp). The REST sections
// of the deploy document are parsed now; SOAP bindings (WSDF imports)
// are recognized and rejected with a clear error until that tier is
// implemented. SALTCONFIG files use the dmconfig trick: a fixed
// header with a magic tag followed by the raw XML text, so wsloadcf
// and wsunloadcf stay trivial.

namespace fux::salt {

struct rest_method {
  std::string name;          // HTTP method: GET, POST, ...
  std::string service;       // Tuxedo service to call
  std::string inputbuffer;   // FML32, STRING, ...
  std::string reposservice;  // optional metadata repository hint
};

struct rest_iservice {
  std::string name;  // URL path segment
  std::vector<rest_method> methods;
};

struct rest_inbound {
  std::string http;   // host:port, empty when not configured
  std::string https;  // host:port, empty when not configured
  std::vector<rest_iservice> services;
};

struct rest_oservice {
  std::string name;           // locally advertised service name
  std::string method;         // HTTP method for the external call
  std::string address;        // endpoint URL
  std::string outputbuffer;   // FML32, STRING, ...
  std::string content_type;   // optional request content type
};

struct rest_outbound {
  std::vector<rest_oservice> services;
};

struct gwinstance {
  std::string id;  // GWInstance id, matched against GWWS CLOPT -i
  bool has_inbound = false;
  bool has_outbound = false;
  rest_inbound inbound;
  rest_outbound outbound;
};

struct saltconfig {
  std::vector<gwinstance> instances;
};

// Parses a SALTDEPLOY document. Throws std::runtime_error with a
// readable message on malformed input.
saltconfig parse(const std::string &xml_text);

// Serializes back to SALTDEPLOY XML text (wsunloadcf).
std::string emit(const saltconfig &cfg);

// Magic+text file format shared with BDMCONFIG.
saltconfig load_file(const std::string &path);
void save_file(const saltconfig &cfg, const std::string &path);

}  // namespace fux::salt
