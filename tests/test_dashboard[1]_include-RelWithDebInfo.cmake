if(EXISTS "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/RelWithDebInfo/test_dashboard.exe")
  if(NOT EXISTS "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/test_dashboard[1]_tests-RelWithDebInfo.cmake" OR
     NOT "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/test_dashboard[1]_tests-RelWithDebInfo.cmake" IS_NEWER_THAN "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/RelWithDebInfo/test_dashboard.exe" OR
     NOT "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/test_dashboard[1]_tests-RelWithDebInfo.cmake" IS_NEWER_THAN "${CMAKE_CURRENT_LIST_FILE}")
    include("C:/Program Files/CMake/share/cmake-3.27/Modules/GoogleTestAddTests.cmake")
    gtest_discover_tests_impl(
      TEST_EXECUTABLE [==[C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/RelWithDebInfo/test_dashboard.exe]==]
      TEST_EXECUTOR [==[]==]
      TEST_WORKING_DIR [==[C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests]==]
      TEST_EXTRA_ARGS [==[]==]
      TEST_PROPERTIES [==[LABELS;integration;TIMEOUT;180]==]
      TEST_PREFIX [==[]==]
      TEST_SUFFIX [==[]==]
      TEST_FILTER [==[]==]
      NO_PRETTY_TYPES [==[FALSE]==]
      NO_PRETTY_VALUES [==[FALSE]==]
      TEST_LIST [==[test_dashboard_TESTS]==]
      CTEST_FILE [==[C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/test_dashboard[1]_tests-RelWithDebInfo.cmake]==]
      TEST_DISCOVERY_TIMEOUT [==[5]==]
      TEST_XML_OUTPUT_DIR [==[]==]
    )
  endif()
  include("C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/tests/test_dashboard[1]_tests-RelWithDebInfo.cmake")
else()
  add_test(test_dashboard_NOT_BUILT test_dashboard_NOT_BUILT)
endif()
