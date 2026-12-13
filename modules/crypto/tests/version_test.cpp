#include <epm/crypto/version.hpp>

int main() {
    return epm::crypto::version() == EPM_CRYPTO_EXPECTED_VERSION ? 0 : 1;
}
