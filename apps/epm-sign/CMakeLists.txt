add_executable(epm_sign source/main.cpp)
set_target_properties(epm_sign PROPERTIES OUTPUT_NAME epm-sign)
target_link_libraries(epm_sign PRIVATE epm::crypto epm::update)
target_compile_features(epm_sign PRIVATE cxx_std_23)

if(WIN32)
  target_compile_definitions(epm_sign PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
