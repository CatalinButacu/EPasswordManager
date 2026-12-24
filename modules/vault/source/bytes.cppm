module;

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <ranges>
#include <span>
#include <system_error>

module epm.vault:bytes;

// -------------------------------------------------------------------------------------------------

namespace epm::vault::detail
{
  using ByteView = std::span<const std::byte>;

  template <typename Buffer>
  concept ByteBuffer = std::same_as<typename Buffer::value_type, std::byte> &&
                       requires(Buffer& buffer, ByteView bytes) {
                         buffer.insert(buffer.end(), bytes.begin(), bytes.end());
                       };

  template <typename Text>
  concept CharRange = std::ranges::contiguous_range<Text> &&
                      std::same_as<std::ranges::range_value_t<Text>, char>;

  // -----------------------------------------------------------------------------------------------

  template <ByteBuffer Buffer, std::integral T>
  auto put(Buffer& out, T value) -> void
  {
    if constexpr (std::endian::native == std::endian::big)
    {
      value = std::byteswap(value);
    }
    const auto bytes = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
    out.insert(out.end(), bytes.begin(), bytes.end());
  }

  // -----------------------------------------------------------------------------------------------

  template <ByteBuffer Buffer, CharRange Text>
  auto put_text(Buffer& out, const Text& text) -> void
  {
    const auto size = static_cast<std::uint32_t>(std::ranges::size(text));
    put(out, size);
    const auto bytes = std::as_bytes(std::span{text});
    out.insert(out.end(), bytes.begin(), bytes.end());
  }

  // -----------------------------------------------------------------------------------------------

  class Reader
  {
  public:
    explicit Reader(ByteView data) noexcept : data_{data}
    {
    }

    // ---------------------------------------------------------------------------------------------

    auto take(std::size_t count) noexcept -> std::expected<ByteView, std::errc>
    {
      const std::size_t left = data_.size() - offset_;
      if (count > left)
      {
        return std::unexpected(std::errc::bad_message);
      }
      const auto part = data_.subspan(offset_, count);
      offset_ += count;
      return part;
    }

    // ---------------------------------------------------------------------------------------------

    template <std::integral T>
    auto get() noexcept -> std::expected<T, std::errc>
    {
      const auto raw = take(sizeof(T));
      if (!raw)
      {
        return std::unexpected(raw.error());
      }

      std::array<std::byte, sizeof(T)> bytes{};
      std::ranges::copy(*raw, bytes.begin());
      auto value = std::bit_cast<T>(bytes);
      if constexpr (std::endian::native == std::endian::big)
      {
        value = std::byteswap(value);
      }
      return value;
    }

    // ---------------------------------------------------------------------------------------------

    template <typename Text>
    auto get_text() -> std::expected<Text, std::errc>
    {
      const auto size = get<std::uint32_t>();
      if (!size)
      {
        return std::unexpected(size.error());
      }
      const auto raw = take(*size);
      if (!raw)
      {
        return std::unexpected(raw.error());
      }

      const auto* first = reinterpret_cast<const char*>(raw->data());
      return Text(first, first + raw->size());
    }

    // ---------------------------------------------------------------------------------------------

    [[nodiscard]] auto done() const noexcept -> bool
    {
      return offset_ == data_.size();
    }

  private:
    ByteView data_;
    std::size_t offset_ = 0;
  };
}

// -------------------------------------------------------------------------------------------------
