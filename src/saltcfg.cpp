// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "saltcfg.h"

#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "xml.h"

namespace fux::salt {

namespace {

std::string attr(const xml::element &e, const char *name,
                 const std::string &dflt = "") {
  const std::string *v = e.attr(name);
  return v != nullptr ? *v : dflt;
}

std::string required_attr(const xml::element &e, const char *name) {
  const std::string *v = e.attr(name);
  if (v == nullptr || v->empty()) {
    throw std::runtime_error("<" + e.name + "> requires attribute '" + name +
                             "'");
  }
  return *v;
}

const xml::element *child(const xml::element &e, const char *name) {
  for (auto &c : e.children) {
    if (c.name == name) {
      return &c;
    }
  }
  return nullptr;
}

rest_inbound parse_inbound_http(const xml::element &http) {
  rest_inbound in;
  const xml::element *network = child(http, "Network");
  if (network == nullptr) {
    throw std::runtime_error("<HTTP> requires a <Network> element");
  }
  in.http = attr(*network, "http");
  in.https = attr(*network, "https");
  if (in.http.empty() && in.https.empty()) {
    throw std::runtime_error("<Network> requires an http or https address");
  }
  for (auto &svc : http.children) {
    if (svc.name != "Service") {
      continue;
    }
    rest_iservice is;
    is.name = required_attr(svc, "name");
    for (auto &m : svc.children) {
      if (m.name != "Method") {
        continue;
      }
      rest_method rm;
      rm.name = required_attr(m, "name");
      rm.service = required_attr(m, "service");
      rm.inputbuffer = required_attr(m, "inputbuffer");
      rm.reposservice = attr(m, "reposservice");
      is.methods.push_back(std::move(rm));
    }
    if (is.methods.empty()) {
      throw std::runtime_error("<Service name=\"" + is.name +
                               "\"> requires at least one <Method>");
    }
    in.services.push_back(std::move(is));
  }
  return in;
}

rest_outbound parse_outbound_http(const xml::element &http) {
  rest_outbound out;
  for (auto &svc : http.children) {
    if (svc.name != "Service") {
      continue;
    }
    rest_oservice os;
    os.name = required_attr(svc, "name");
    os.method = required_attr(svc, "method");
    os.address = required_attr(svc, "address");
    os.outputbuffer = required_attr(svc, "outputbuffer");
    os.content_type = attr(svc, "content-type");
    out.services.push_back(std::move(os));
  }
  return out;
}

gwinstance parse_instance(const xml::element &e) {
  gwinstance gw;
  gw.id = required_attr(e, "id");
  for (auto &section : e.children) {
    if (section.name == "Inbound") {
      const xml::element *http = child(section, "HTTP");
      if (http == nullptr) {
        if (child(section, "Binding") != nullptr) {
          throw std::runtime_error(
              "GWInstance '" + gw.id +
              "': SOAP inbound bindings are not supported yet");
        }
        continue;
      }
      gw.inbound = parse_inbound_http(*http);
      gw.has_inbound = true;
    } else if (section.name == "Outbound") {
      const xml::element *http = child(section, "HTTP");
      if (http == nullptr) {
        if (child(section, "Binding") != nullptr) {
          throw std::runtime_error(
              "GWInstance '" + gw.id +
              "': SOAP outbound bindings are not supported yet");
        }
        continue;
      }
      gw.outbound = parse_outbound_http(*http);
      gw.has_outbound = true;
    }
  }
  return gw;
}

struct header {
  char magic[8];
  uint32_t hdr_size;
  uint32_t version;
  uint64_t text_size;
};

}  // namespace

saltconfig parse(const std::string &xml_text) {
  xml::parser p(xml_text);
  xml::element root = p.parse_document();
  if (root.name != "SALTDEPLOY") {
    throw std::runtime_error("document element must be <SALTDEPLOY>");
  }
  const xml::element *deployment = child(root, "Deployment");
  if (deployment == nullptr) {
    throw std::runtime_error("<SALTDEPLOY> requires <Deployment>");
  }
  saltconfig cfg;
  for (auto &d : deployment->children) {
    if (d.name == "WSGateway") {
      for (auto &gw : d.children) {
        if (gw.name == "GWInstance") {
          cfg.instances.push_back(parse_instance(gw));
        }
      }
    } else if (d.name == "WSDF") {
      throw std::runtime_error(
          "WSDF imports (SOAP) are not supported yet");
    }
  }
  if (cfg.instances.empty()) {
    throw std::runtime_error("no <GWInstance> defined");
  }
  return cfg;
}

std::string emit(const saltconfig &cfg) {
  std::ostringstream out;
  out << "<SALTDEPLOY>\n<Deployment>\n<WSGateway>\n";
  for (auto &gw : cfg.instances) {
    out << "<GWInstance id=\"" << gw.id << "\">\n";
    if (gw.has_inbound) {
      out << "<Inbound>\n<HTTP>\n<Network";
      if (!gw.inbound.http.empty()) {
        out << " http=\"" << gw.inbound.http << "\"";
      }
      if (!gw.inbound.https.empty()) {
        out << " https=\"" << gw.inbound.https << "\"";
      }
      out << "/>\n";
      for (auto &svc : gw.inbound.services) {
        out << "<Service name=\"" << svc.name << "\">\n";
        for (auto &m : svc.methods) {
          out << "<Method name=\"" << m.name << "\" service=\"" << m.service
              << "\" inputbuffer=\"" << m.inputbuffer << "\"";
          if (!m.reposservice.empty()) {
            out << " reposservice=\"" << m.reposservice << "\"";
          }
          out << "/>\n";
        }
        out << "</Service>\n";
      }
      out << "</HTTP>\n</Inbound>\n";
    }
    if (gw.has_outbound) {
      out << "<Outbound>\n<HTTP>\n";
      for (auto &svc : gw.outbound.services) {
        out << "<Service name=\"" << svc.name << "\" method=\"" << svc.method
            << "\" address=\"" << svc.address << "\" outputbuffer=\""
            << svc.outputbuffer << "\"";
        if (!svc.content_type.empty()) {
          out << " content-type=\"" << svc.content_type << "\"";
        }
        out << "/>\n";
      }
      out << "</HTTP>\n</Outbound>\n";
    }
    out << "</GWInstance>\n";
  }
  out << "</WSGateway>\n</Deployment>\n</SALTDEPLOY>\n";
  return out.str();
}

saltconfig load_file(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot open " + path);
  }
  header hdr = {};
  in.read(reinterpret_cast<char *>(&hdr), sizeof(hdr));
  if (memcmp(hdr.magic, "FUXSALT01", 8) != 0 || hdr.hdr_size != sizeof(hdr)) {
    throw std::runtime_error("not a fuxedo SALTCONFIG file");
  }
  std::string text(hdr.text_size, '\0');
  in.read(text.data(), hdr.text_size);
  if (static_cast<uint64_t>(in.gcount()) != hdr.text_size) {
    throw std::runtime_error("truncated SALTCONFIG file");
  }
  return parse(text);
}

void save_file(const saltconfig &cfg, const std::string &path) {
  std::string text = emit(cfg);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    throw std::runtime_error("cannot write " + path);
  }
  header hdr = {};
  memcpy(hdr.magic, "FUXSALT01", 8);
  hdr.hdr_size = sizeof(hdr);
  hdr.version = 1;
  hdr.text_size = text.size();
  out.write(reinterpret_cast<char *>(&hdr), sizeof(hdr));
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

}  // namespace fux::salt
