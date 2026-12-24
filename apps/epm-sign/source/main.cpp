// Update manifest signing tool
#include <algorithm>
#include <compare>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#if defined(_WIN32)
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

import epm.crypto;
import epm.update;

using epm::crypto::SecretText;

// -------------------------------------------------------------------------------------------------

namespace
{
  constexpr std::size_t input_limit = 4096;

  // -----------------------------------------------------------------------------------------------

  class ConsoleEcho
  {
  public:
    ConsoleEcho() = default;
    ConsoleEcho(const ConsoleEcho&) = delete;
    ConsoleEcho(ConsoleEcho&&) = delete;
    auto operator=(const ConsoleEcho&) -> ConsoleEcho& = delete;
    auto operator=(ConsoleEcho&&) -> ConsoleEcho& = delete;

    ~ConsoleEcho()
    {
      if (hidden_)
      {
        restore();
      }
    }

    // ---------------------------------------------------------------------------------------------

    auto hide() noexcept -> bool
    {
#if defined(_WIN32)
      input_ = GetStdHandle(STD_INPUT_HANDLE);
      if (input_ == nullptr || input_ == INVALID_HANDLE_VALUE)
      {
        return false;
      }
      if (!GetConsoleMode(input_, &mode_))
      {
        return false;
      }

      hidden_ = SetConsoleMode(input_, mode_ & ~static_cast<DWORD>(ENABLE_ECHO_INPUT)) != 0;
#else
      if (tcgetattr(STDIN_FILENO, &mode_) != 0)
      {
        return false;
      }
      auto hidden = mode_;
      hidden.c_lflag &= ~static_cast<tcflag_t>(ECHO | ECHONL);
      hidden_ = tcsetattr(STDIN_FILENO, TCSANOW, &hidden) == 0;
#endif
      return hidden_;
    }

    // ---------------------------------------------------------------------------------------------

    auto restore() noexcept -> bool
    {
#if defined(_WIN32)
      const auto restored = SetConsoleMode(input_, mode_) != 0;
#else
      const auto restored = tcsetattr(STDIN_FILENO, TCSANOW, &mode_) == 0;
#endif
      hidden_ = !restored;
      return restored;
    }

  private:
#if defined(_WIN32)
    HANDLE input_ = nullptr;
    DWORD mode_ = 0;
#else
    termios mode_{};
#endif
    bool hidden_ = false;
  };

  // -----------------------------------------------------------------------------------------------

  struct PasswordLine
  {
    PasswordLine() = default;
    PasswordLine(const PasswordLine&) = delete;
    PasswordLine(PasswordLine&&) = delete;
    auto operator=(const PasswordLine&) -> PasswordLine& = delete;
    auto operator=(PasswordLine&&) -> PasswordLine& = delete;

    std::string text;

    ~PasswordLine()
    {
      epm::crypto::wipe(text);
    }
  };

  // -----------------------------------------------------------------------------------------------

  auto read_password(std::string_view prompt) -> std::expected<SecretText, std::errc>
  {
    std::cerr << prompt;
    ConsoleEcho echo;
    if (!echo.hide())
    {
      std::cerr << '\n';
      return std::unexpected(std::errc::io_error);
    }

    PasswordLine line;
    const auto read = static_cast<bool>(std::getline(std::cin, line.text));
    const auto restored = echo.restore();
    std::cerr << '\n';
    if (!read || !restored)
    {
      return std::unexpected(std::errc::io_error);
    }

    const auto first = line.text.begin();
    const auto last = line.text.end();
    return SecretText{first, last};
  }

  // -----------------------------------------------------------------------------------------------

  auto path_exists(const std::filesystem::path& path) -> std::expected<bool, std::errc>
  {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error == std::errc::no_such_file_or_directory)
    {
      return false;
    }
    if (error)
    {
      return std::unexpected(std::errc::io_error);
    }
    return std::filesystem::exists(status);
  }

  // -----------------------------------------------------------------------------------------------

  auto read_file(const std::filesystem::path& path) -> std::expected<std::string, std::errc>
  {
    std::ifstream file{path, std::ios::binary};
    if (!file)
    {
      return std::unexpected(std::errc::io_error);
    }

    std::string contents(input_limit + 1, '\0');
    auto* data = contents.data();
    file.read(data, input_limit + 1);
    const auto count = file.gcount();
    if (file.bad())
    {
      return std::unexpected(std::errc::io_error);
    }
    if (!file.eof())
    {
      return std::unexpected(std::errc::file_too_large);
    }

    contents.resize(static_cast<std::size_t>(count));
    return contents;
  }

  // -----------------------------------------------------------------------------------------------

  auto write_file(const std::filesystem::path& path, std::span<const std::byte> bytes,
                  std::ios::openmode mode) -> bool
  {
    std::ofstream file{path, std::ios::binary | mode};
    if (!file)
    {
      return false;
    }
    const auto* data = reinterpret_cast<const char*>(bytes.data());
    const auto size = static_cast<std::streamsize>(bytes.size());
    file.write(data, size);
    file.close();
    return static_cast<bool>(file);
  }

  // -----------------------------------------------------------------------------------------------

  auto public_hex(std::span<const std::byte, epm::crypto::sign_public_size> key) -> std::string
  {
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(2 * epm::crypto::sign_public_size + 1);
    for (const auto byte : key)
    {
      const auto value = std::to_integer<unsigned int>(byte);
      hex.push_back(digits[value >> 4]);
      hex.push_back(digits[value & 0x0f]);
    }
    return hex;
  }

  // -----------------------------------------------------------------------------------------------

  auto fail(std::string_view message) -> int
  {
    std::cerr << message << '\n';
    return 1;
  }

  // -----------------------------------------------------------------------------------------------

  auto confirm_password(const SecretText& password) -> int
  {
    const auto repeated = read_password("Repeat password: ");
    if (!repeated)
    {
      return fail("Could not read a hidden password.");
    }
    if (!std::ranges::equal(password, *repeated))
    {
      return fail("Passwords do not match.");
    }
    return 0;
  }

  // -----------------------------------------------------------------------------------------------

  auto generate_key_files(const std::filesystem::path& key_path,
                          const std::filesystem::path& public_path,
                          const SecretText& password) -> int
  {
    const auto keys = epm::crypto::make_sign_keys();
    if (!keys)
    {
      return fail("Could not generate a signing key.");
    }

    const auto secret = keys->secret.bytes();
    const std::span password_text{password};
    const auto password_bytes = std::as_bytes(password_text);
    const auto sealed =
        epm::update::seal_key_file(secret, password_bytes, epm::crypto::kdf_moderate);
    if (!sealed)
    {
      return fail("Could not protect the signing key.");
    }

    auto hex = public_hex(keys->public_key);
    hex.push_back('\n');
    const std::span public_text{hex};
    const auto public_bytes = std::as_bytes(public_text);
    if (!write_file(key_path, *sealed, std::ios::noreplace))
    {
      return fail("Could not create update.key.");
    }
    if (!write_file(public_path, public_bytes, std::ios::noreplace))
    {
      return fail("Could not create update.pub.");
    }

    std::cout << hex;
    return 0;
  }

  // -----------------------------------------------------------------------------------------------

  auto keygen(const std::filesystem::path& folder) -> int
  {
    const auto key_path = folder / "update.key";
    const auto public_path = folder / "update.pub";
    const auto key_exists = path_exists(key_path);
    const auto public_exists = path_exists(public_path);
    if (!key_exists || !public_exists)
    {
      return fail("Could not check the output paths.");
    }
    if (*key_exists || *public_exists)
    {
      return fail("update.key or update.pub already exists.");
    }

    const auto password = read_password("Password: ");
    if (!password)
    {
      return fail("Could not read a hidden password.");
    }

    const auto confirmation = confirm_password(*password);
    if (confirmation != 0)
    {
      return confirmation;
    }
    if (password->size() < 12)
    {
      return fail("Password must be at least 12 characters.");
    }

    return generate_key_files(key_path, public_path, *password);
  }

  // -----------------------------------------------------------------------------------------------

  auto write_signature(const std::filesystem::path& manifest_path,
                       const epm::crypto::SecretBuffer& key) -> int
  {
    const auto manifest = read_file(manifest_path);
    if (!manifest)
    {
      return fail("Could not read the manifest or it is too large.");
    }
    const auto parsed = epm::update::parse_manifest(*manifest);
    if (!parsed)
    {
      return fail("Invalid update manifest.");
    }

    const std::span manifest_text{*manifest};
    const auto manifest_bytes = std::as_bytes(manifest_text);
    const auto secret = key.bytes();
    const auto signature = epm::crypto::sign(secret, manifest_bytes);
    if (!signature)
    {
      return fail("Could not sign the update manifest.");
    }

    auto signature_path = manifest_path;
    signature_path += ".sig";
    if (!write_file(signature_path, *signature, std::ios::trunc))
    {
      return fail("Could not write the manifest signature.");
    }
    return 0;
  }

  // -----------------------------------------------------------------------------------------------

  auto sign_manifest(const std::filesystem::path& key_path,
                     const std::filesystem::path& manifest_path) -> int
  {
    const auto password = read_password("Password: ");
    if (!password)
    {
      return fail("Could not read a hidden password.");
    }

    const auto key_file = read_file(key_path);
    if (!key_file)
    {
      return fail("Could not read the signing key file.");
    }

    const std::span key_text{*key_file};
    const auto key_bytes = std::as_bytes(key_text);
    const std::span password_text{*password};
    const auto password_bytes = std::as_bytes(password_text);
    const auto key = epm::update::open_key_file(key_bytes, password_bytes);
    if (!key)
    {
      return fail("Could not unlock the signing key.");
    }

    return write_signature(manifest_path, *key);
  }
}

// -------------------------------------------------------------------------------------------------

auto main(int argc, char* argv[]) -> int
{
  if (argc == 3 && std::string_view{argv[1]} == "keygen")
  {
    return keygen(argv[2]);
  }
  if (argc == 4 && std::string_view{argv[1]} == "sign")
  {
    return sign_manifest(argv[2], argv[3]);
  }
  std::cerr << "Usage: epm-sign keygen <folder>\n"
               "       epm-sign sign <update.key> <manifest>\n";
  return 2;
}

// -------------------------------------------------------------------------------------------------
