// The TxRPC trio without an application context, pinned on 12.2.2:
// tx_info answers TX_PROTOCOL_ERROR (never touches configuration,
// never throws), tx_open answers TX_FAIL, tx_close answers TX_OK.
#include <catch.hpp>

#include <tx.h>

TEST_CASE("tx_open/tx_close/tx_info without a context", "[tx]") {
  TXINFO info;
  REQUIRE(tx_info(&info) == TX_PROTOCOL_ERROR);
  REQUIRE(tx_info(nullptr) == TX_PROTOCOL_ERROR);
  REQUIRE(tx_open() == TX_FAIL);
  REQUIRE(tx_close() == TX_OK);
  // the calls stay repeatable
  REQUIRE(tx_close() == TX_OK);
  REQUIRE(tx_info(&info) == TX_PROTOCOL_ERROR);
}
