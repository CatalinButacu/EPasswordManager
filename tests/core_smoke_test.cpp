// M0 smoke test: core links and reports its version.
#include <cstdio>

#include "epm/config.h"
#include "epm/version.h"

int main() {
    if (epm::version() != EPM_VERSION) {
        std::puts("FAIL: version() does not match EPM_VERSION");
        return 1;
    }
    if (epm::version().empty()) {
        std::puts("FAIL: version() is empty");
        return 1;
    }
    std::puts("OK");
    return 0;
}
