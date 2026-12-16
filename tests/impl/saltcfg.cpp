// This file is part of Fuxedo
// Copyright (C) 2017 Aivars Kalvans <aivars.kalvans@gmail.com>

#include "test-runner.h"

#include <stdexcept>
#include <string>

#include "../../src/saltcfg.h"

static const char *kDeploy = R"(
<SALTDEPLOY>
<Deployment>
<WSGateway>
<GWInstance id="GW1">
<Inbound>
<HTTP>
<Network http="127.0.0.1:18080" https="127.0.0.1:18443"/>
<Service name="restapp">
<Method name="GET" service="GETDATA" inputbuffer="FML32"/>
<Method name="POST" service="POSTDATA" inputbuffer="FML32" reposservice="repo1"/>
</Service>
</HTTP>
</Inbound>
<Outbound>
<HTTP>
<Service name="EXTCALL" method="POST" address="http://example.com/api" outputbuffer="FML32" content-type="application/json"/>
</HTTP>
</Outbound>
</GWInstance>
<GWInstance id="GW2">
<Inbound>
<HTTP>
<Network http="0.0.0.0:28080"/>
<Service name="ping">
<Method name="GET" service="PING" inputbuffer="STRING"/>
</Service>
</HTTP>
</Inbound>
</GWInstance>
</WSGateway>
</Deployment>
</SALTDEPLOY>
)";

TEST_CASE("saltcfg parses REST inbound and outbound sections",
          "[saltcfg]") {
  auto cfg = fux::salt::parse(kDeploy);
  REQUIRE(cfg.instances.size() == 2);

  auto &gw1 = cfg.instances[0];
  CHECK(gw1.id == "GW1");
  REQUIRE(gw1.has_inbound);
  CHECK(gw1.inbound.http == "127.0.0.1:18080");
  CHECK(gw1.inbound.https == "127.0.0.1:18443");
  REQUIRE(gw1.inbound.services.size() == 1);
  CHECK(gw1.inbound.services[0].name == "restapp");
  REQUIRE(gw1.inbound.services[0].methods.size() == 2);
  CHECK(gw1.inbound.services[0].methods[0].name == "GET");
  CHECK(gw1.inbound.services[0].methods[0].service == "GETDATA");
  CHECK(gw1.inbound.services[0].methods[0].inputbuffer == "FML32");
  CHECK(gw1.inbound.services[0].methods[1].reposservice == "repo1");

  REQUIRE(gw1.has_outbound);
  REQUIRE(gw1.outbound.services.size() == 1);
  CHECK(gw1.outbound.services[0].name == "EXTCALL");
  CHECK(gw1.outbound.services[0].method == "POST");
  CHECK(gw1.outbound.services[0].address == "http://example.com/api");
  CHECK(gw1.outbound.services[0].outputbuffer == "FML32");
  CHECK(gw1.outbound.services[0].content_type == "application/json");

  auto &gw2 = cfg.instances[1];
  CHECK(gw2.id == "GW2");
  CHECK(!gw2.has_outbound);
  REQUIRE(gw2.inbound.services.size() == 1);
  CHECK(gw2.inbound.services[0].methods[0].inputbuffer == "STRING");
}

TEST_CASE("saltcfg emit round trips", "[saltcfg]") {
  auto cfg = fux::salt::parse(kDeploy);
  auto again = fux::salt::parse(fux::salt::emit(cfg));
  CHECK(fux::salt::emit(again) == fux::salt::emit(cfg));
}

TEST_CASE("saltcfg rejects malformed documents", "[saltcfg]") {
  CHECK_THROWS(fux::salt::parse("<WRONG/>"));
  CHECK_THROWS(fux::salt::parse("<SALTDEPLOY/>"));
  // Method without service attribute
  CHECK_THROWS(fux::salt::parse(
      "<SALTDEPLOY><Deployment><WSGateway><GWInstance id='G'>"
      "<Inbound><HTTP><Network http='h:1'/><Service name='s'>"
      "<Method name='GET' inputbuffer='FML32'/></Service></HTTP>"
      "</Inbound></GWInstance></WSGateway></Deployment></SALTDEPLOY>"));
  // Service without any method
  CHECK_THROWS(fux::salt::parse(
      "<SALTDEPLOY><Deployment><WSGateway><GWInstance id='G'>"
      "<Inbound><HTTP><Network http='h:1'/><Service name='s'>"
      "</Service></HTTP></Inbound></GWInstance></WSGateway>"
      "</Deployment></SALTDEPLOY>"));
  // Network without addresses
  CHECK_THROWS(fux::salt::parse(
      "<SALTDEPLOY><Deployment><WSGateway><GWInstance id='G'>"
      "<Inbound><HTTP><Network/></HTTP></Inbound></GWInstance>"
      "</WSGateway></Deployment></SALTDEPLOY>"));
  // SOAP bindings are recognized but not implemented yet
  CHECK_THROWS_WITH(fux::salt::parse(
      "<SALTDEPLOY><Deployment><WSGateway><GWInstance id='G'>"
      "<Inbound><Binding ref='b1'/></Inbound></GWInstance></WSGateway>"
      "</Deployment></SALTDEPLOY>"),
      "GWInstance 'G': SOAP inbound bindings are not supported yet");
  // no instances at all
  CHECK_THROWS(fux::salt::parse(
      "<SALTDEPLOY><Deployment><WSGateway></WSGateway></Deployment>"
      "</SALTDEPLOY>"));
}
