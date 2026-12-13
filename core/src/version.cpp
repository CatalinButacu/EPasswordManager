#include "epm/version.h"

#include "epm/config.h"

namespace epm {

std::string_view version() noexcept {
    return EPM_VERSION;
}

std::string_view features() noexcept {
#if EPM_WITH_SYNC && EPM_WITH_HIBP
    return "sync,hibp";
#elif EPM_WITH_SYNC
    return "sync";
#elif EPM_WITH_HIBP
    return "hibp";
#else
    return "";
#endif
}

}  // namespace epm
