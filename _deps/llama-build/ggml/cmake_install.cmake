# Install script for directory: C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "C:/Program Files/HelpCoderCpp")
endif()
string(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
if(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  if(BUILD_TYPE)
    string(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  else()
    set(CMAKE_INSTALL_CONFIG_NAME "Release")
  endif()
  message(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
endif()

# Set the component getting installed.
if(NOT CMAKE_INSTALL_COMPONENT)
  if(COMPONENT)
    message(STATUS "Install component: \"${COMPONENT}\"")
    set(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  else()
    set(CMAKE_INSTALL_COMPONENT)
  endif()
endif()

# Is this installation the result of a crosscompile?
if(NOT DEFINED CMAKE_CROSSCOMPILING)
  set(CMAKE_CROSSCOMPILING "FALSE")
endif()

if(NOT CMAKE_INSTALL_LOCAL_ONLY)
  # Include the install script for the subdirectory.
  include("C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/cmake_install.cmake")
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Dd][Ee][Bb][Uu][Gg])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/Debug/ggml.lib")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/Release/ggml.lib")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Mm][Ii][Nn][Ss][Ii][Zz][Ee][Rr][Ee][Ll])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/MinSizeRel/ggml.lib")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ww][Ii][Tt][Hh][Dd][Ee][Bb][Ii][Nn][Ff][Oo])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/RelWithDebInfo/ggml.lib")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include" TYPE FILE FILES
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-cpu.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-alloc.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-backend.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-blas.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-cann.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-cpp.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-cuda.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-opt.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-metal.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-rpc.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-virtgpu.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-sycl.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-vulkan.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-webgpu.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-zendnn.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/ggml-openvino.h"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/include/gguf.h"
    )
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  if(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Dd][Ee][Bb][Uu][Gg])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/Debug/ggml-base.lib")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/Release/ggml-base.lib")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Mm][Ii][Nn][Ss][Ii][Zz][Ee][Rr][Ee][Ll])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/MinSizeRel/ggml-base.lib")
  elseif(CMAKE_INSTALL_CONFIG_NAME MATCHES "^([Rr][Ee][Ll][Ww][Ii][Tt][Hh][Dd][Ee][Bb][Ii][Nn][Ff][Oo])$")
    file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/RelWithDebInfo/ggml-base.lib")
  endif()
endif()

if(CMAKE_INSTALL_COMPONENT STREQUAL "Unspecified" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib/cmake/ggml" TYPE FILE FILES
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/ggml-config.cmake"
    "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/ggml-config-version.cmake"
    )
endif()

