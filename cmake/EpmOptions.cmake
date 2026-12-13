# Build switches. Editions are combinations of these switches.
# Example (offline-only build):
#   cmake --preset windows-release -DEPM_WITH_SYNC=OFF -DEPM_WITH_HIBP=OFF

option(EPM_BUILD_APP "Build the Qt app (OFF = core and tests only)" ON)
option(EPM_WITH_SYNC "Compile the sync feature" ON)
option(EPM_WITH_HIBP "Compile the breach check (Have I Been Pwned)" ON)

message(STATUS "EPM ${PROJECT_VERSION}: app=${EPM_BUILD_APP} sync=${EPM_WITH_SYNC} hibp=${EPM_WITH_HIBP}")
