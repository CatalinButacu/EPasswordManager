#pragma once

#include <string_view>

namespace epm {

// App version, for example "0.1.0". Comes from project() in CMakeLists.txt.
std::string_view version() noexcept;

// Compiled features, for example "sync,hibp". Empty when none.
std::string_view features() noexcept;

}  // namespace epm
