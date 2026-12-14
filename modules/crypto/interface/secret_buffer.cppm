module;

#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <system_error>

export module epm.crypto:secret_buffer;

// ---------------------------------------------------------------------------------------------------------------------

export namespace epm::crypto
{
  inline namespace v0
  {
    struct SodiumFree
    {
      auto operator()(std::byte* data) const noexcept -> void;
    };

    class SecretBuffer
    {
    public:
      [[nodiscard]] static auto allocate(std::size_t size) noexcept -> std::expected<SecretBuffer, std::errc>;

      [[nodiscard]] auto bytes() noexcept -> std::span<std::byte>;
      [[nodiscard]] auto bytes() const noexcept -> std::span<const std::byte>;
      [[nodiscard]] auto size() const noexcept -> std::size_t;
      [[nodiscard]] auto empty() const noexcept -> bool;

    private:
      std::unique_ptr<std::byte[], SodiumFree> data_;
      std::size_t size_ = 0;
    };
  }
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::bytes() noexcept -> std::span<std::byte>
{
  return {data_.get(), size()};
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::bytes() const noexcept -> std::span<const std::byte>
{
  return {data_.get(), size()};
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::size() const noexcept -> std::size_t
{
  return data_ ? size_ : 0;
}

// ---------------------------------------------------------------------------------------------------------------------

inline auto epm::crypto::SecretBuffer::empty() const noexcept -> bool
{
  return data_ == nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
