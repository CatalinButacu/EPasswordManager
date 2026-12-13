#include <epm/crypto/secret_text.hpp>

#include <algorithm>
#include <array>
#include <print>
#include <string_view>

using epm::crypto::SecretText;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
  auto check(bool condition, const char* name) -> bool
  {
    if (!condition)
    {
      std::println("FAIL: {}", name);
    }
    return condition;
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto wipe_zeroes_memory() -> bool
  {
    std::array<char, 8> data{'s', 'e', 'c', 'r', 'e', 't', '!', '!'};
    epm::crypto::wipe(data.data(), data.size());
    return check(std::ranges::all_of(data, [](char c) -> bool { return c == 0; }), "wipe zeroes memory");
  }

  // -------------------------------------------------------------------------------------------------------------------

  auto secret_text_holds_and_grows() -> bool
  {
    constexpr std::string_view password = "correct horse battery staple";
    SecretText text(password.begin(), password.end());
    for (int i = 0; i < 100; ++i)
    {
      text.push_back('x');
    }
    SecretText copy = text;
    return check(std::string_view{text.data(), password.size()} == password, "keeps content after growth") &&
           check(copy == text, "copy equals original");
  }
}

// ---------------------------------------------------------------------------------------------------------------------

auto main() -> int
{
  const bool ok = wipe_zeroes_memory() && secret_text_holds_and_grows();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
