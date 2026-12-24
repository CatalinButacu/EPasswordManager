// Argon2id: OpenSSL provider and private thread context
#ifndef EPM_CRYPTO_ARGON2_HPP
#define EPM_CRYPTO_ARGON2_HPP

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#include <openssl/thread.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <system_error>

namespace epm::crypto::detail
{
  struct Argon2Cost
  {
    std::uint32_t passes;
    std::uint32_t memory_kib;
    std::uint32_t lanes;
    std::uint32_t threads;
  };

  using Argon2Result = std::expected<void, std::errc>;

  // -----------------------------------------------------------------------------------------------

  inline auto argon2_threads(OSSL_LIB_CTX* context, std::uint32_t requested) noexcept
      -> std::uint32_t
  {
    if (requested <= 1)
    {
      return 1;
    }
    const auto support = OSSL_get_thread_support_flags();
    if ((support & OSSL_THREAD_SUPPORT_FLAG_THREAD_POOL) == 0)
    {
      return 1;
    }

    return OSSL_set_max_threads(context, requested) == 1 ? requested : 1;
  }

  // -----------------------------------------------------------------------------------------------

  inline auto argon2_derive(EVP_KDF_CTX* kdf, std::span<std::byte> key,
                            std::span<const std::byte> password, std::span<const std::byte> salt,
                            Argon2Cost cost) noexcept -> Argon2Result
  {
    std::uint32_t version = 0x13;
    int early_clean = 1;
    const OSSL_PARAM params[]{
      OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD,
                                        const_cast<std::byte*>(password.data()), password.size()),
      OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT,
                                        const_cast<std::byte*>(salt.data()), salt.size()),

      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &cost.passes),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &cost.memory_kib),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &cost.lanes),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_THREADS, &cost.threads),
      OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_VERSION, &version),
      OSSL_PARAM_construct_int(OSSL_KDF_PARAM_EARLY_CLEAN, &early_clean),
      OSSL_PARAM_construct_end()};

    if (EVP_KDF_derive(kdf, reinterpret_cast<unsigned char*>(key.data()), key.size(), params) != 1)
    {
      return std::unexpected(std::errc::not_enough_memory);
    }
    return {};
  }

  // -----------------------------------------------------------------------------------------------

  inline auto argon2id(std::span<std::byte> key, std::span<const std::byte> password,
                       std::span<const std::byte> salt, Argon2Cost cost) noexcept -> Argon2Result
  {
    const std::unique_ptr<OSSL_LIB_CTX, decltype(&OSSL_LIB_CTX_free)> library{
      OSSL_LIB_CTX_new(), OSSL_LIB_CTX_free};
    if (!library)
    {
      return std::unexpected(std::errc::not_enough_memory);
    }

    cost.threads = argon2_threads(library.get(), cost.threads);
    const std::unique_ptr<EVP_KDF, decltype(&EVP_KDF_free)> algorithm{
      EVP_KDF_fetch(library.get(), "ARGON2ID", nullptr), EVP_KDF_free};
    if (!algorithm)
    {
      return std::unexpected(std::errc::not_supported);
    }

    const std::unique_ptr<EVP_KDF_CTX, decltype(&EVP_KDF_CTX_free)> kdf{
      EVP_KDF_CTX_new(algorithm.get()), EVP_KDF_CTX_free};
    if (!kdf)
    {
      return std::unexpected(std::errc::not_enough_memory);
    }

    return argon2_derive(kdf.get(), key, password, salt, cost);
  }
}

#endif
