include(FetchContent)
set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_Declare(googletest GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG 063de7e9578f82b369302001269680b4b1553359)  # 1.18.0
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

# hc_test(<nome> <etichetta> <librerie...>): sorgente in <etichetta>/<nome>.cpp
function(hc_test name label)
  add_executable(${name} ${label}/${name}.cpp)
  target_link_libraries(${name} PRIVATE ${ARGN} GTest::gtest_main)
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  hc_warnings(${name})
  gtest_discover_tests(${name} DISCOVERY_MODE PRE_TEST PROPERTIES LABELS ${label} TIMEOUT 180)
endfunction()

hc_test(test_utils unit hc_utils)
hc_test(test_core unit hc_core)
hc_test(test_database unit hc_database)
hc_test(test_diff unit hc_patch)
# llama-server simulato: il comportamento dipende dal file "modello".
add_executable(fake_llama_server fake_llama_server.cpp)
target_link_libraries(fake_llama_server PRIVATE hc_httplib)
include(more_tests.cmake OPTIONAL)
