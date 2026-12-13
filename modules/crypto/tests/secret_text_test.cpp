#include <epm/crypto/secret_text.hpp>

#include <algorithm>
#include <array>
#include <print>
#include <string_view>

using epm::crypto::SecretText;

// ---------------------------------------------------------------------------------------------------------------------

namespace
{
bool check(bool condition, const char* name)
{
  if (!condition)
  {
    std::println("FAIL: {}", name);
  }
  return condition;
}

// ---------------------------------------------------------------------------------------------------------------------

bool wipe_zeroes_memory()
{
  std::array<char, 8> data{'s', 'e', 'c', 'r', 'e', 't', '!', '!'};
  epm::crypto::wipe(data.data(), data.size());
  return check(std::ranges::all_of(data, [](char c) { return c == 0; }), "wipe zeroes memory");
}

// ---------------------------------------------------------------------------------------------------------------------

bool secret_text_holds_and_grows()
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

int main()
{
  const bool ok = wipe_zeroes_memory() && secret_text_holds_and_grows();
  return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------------------
