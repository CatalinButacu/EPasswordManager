module;

#include <sodium.h>

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

module epm.crypto;

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::to_hex(std::span<const std::byte> data) -> std::string
{
  if (data.empty())
  {
    return {};
  }

  std::string text(data.size() * 2 + 1, '\0');
  sodium_bin2hex(text.data(), text.size(), reinterpret_cast<const unsigned char*>(data.data()), data.size());
  text.pop_back();
  return text;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::to_base64(std::span<const std::byte> data) -> std::string
{
  if (data.empty())
  {
    return {};
  }

  constexpr auto variant = sodium_base64_VARIANT_ORIGINAL;
  std::string text(sodium_base64_ENCODED_LEN(data.size(), variant), '\0');
  sodium_bin2base64(text.data(), text.size(), reinterpret_cast<const unsigned char*>(data.data()), data.size(),
                    variant);
  text.pop_back();
  return text;
}

// ---------------------------------------------------------------------------------------------------------------------

auto epm::crypto::from_base64(std::string_view text) -> std::expected<std::vector<std::byte>, std::errc>
{
  if (text.empty())
  {
    return std::vector<std::byte>{};
  }
  if (text.size() % 4 != 0)
  {
    return std::unexpected(std::errc::invalid_argument);
  }

  std::vector<std::byte> data(text.size() / 4 * 3);
  std::size_t size = 0;
  if (sodium_base642bin(reinterpret_cast<unsigned char*>(data.data()), data.size(), text.data(), text.size(), nullptr,
                        &size, nullptr, sodium_base64_VARIANT_ORIGINAL) != 0)
  {
    return std::unexpected(std::errc::invalid_argument);
  }
  data.resize(size);
  return data;
}

// ---------------------------------------------------------------------------------------------------------------------
