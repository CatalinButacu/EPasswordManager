#include <epm/crypto/init.hpp>

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("initialize can be called twice")
{
  CHECK(epm::crypto::initialize());
  CHECK(epm::crypto::initialize());
}

// ---------------------------------------------------------------------------------------------------------------------
