#include <span>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

import epm.crypto;

TEST_CASE("SHA-256 matches the empty and abc test vectors")
{
  constexpr std::string_view abc = "abc";
  CHECK(epm::crypto::to_hex(epm::crypto::sha256({})) ==
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(epm::crypto::to_hex(epm::crypto::sha256(std::as_bytes(std::span(abc)))) ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}
