#include <epm/crypto/init.hpp>

int main() {
    const bool first = epm::crypto::initialize();
    const bool second = epm::crypto::initialize();
    return first && second ? 0 : 1;
}
