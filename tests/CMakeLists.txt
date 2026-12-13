# Tests for epm::core. Plain asserts in M0. Catch2 comes in M1.

add_executable(epm_core_smoke_test core_smoke_test.cpp)
target_link_libraries(epm_core_smoke_test PRIVATE epm::core)
epm_set_warnings(epm_core_smoke_test)

add_test(NAME core.version COMMAND epm_core_smoke_test)
