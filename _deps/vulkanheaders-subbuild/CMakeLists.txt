# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.27.1)

# Reject any attempt to use a toolchain file. We must not use one because
# we could be downloading it here. If the CMAKE_TOOLCHAIN_FILE environment
# variable is set, the cache variable will have been initialized from it.
unset(CMAKE_TOOLCHAIN_FILE CACHE)
unset(ENV{CMAKE_TOOLCHAIN_FILE})

# We name the project and the target for the ExternalProject_Add() call
# to something that will highlight to the user what we are working on if
# something goes wrong and an error message is produced.

project(vulkanheaders-populate NONE)



include(ExternalProject)
ExternalProject_Add(vulkanheaders-populate
                     "UPDATE_DISCONNECTED" "True" "EXTERNALPROJECT_INTERNAL_ARGUMENT_SEPARATOR" "DOWNLOAD_COMMAND" "C:/Program Files/CMake/bin/cmake.exe" "-DREPO=https://github.com/KhronosGroup/Vulkan-Headers.git" "-DTAG=vulkan-sdk-1.4.363.0" "-DCOMMIT=6802bb4733b63ed5efd3adb308a6c885ef180ea1" "-DDIR=<SOURCE_DIR>" "-P" "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/cmake/CloneAtTag.cmake" "SOURCE_SUBDIR" "none"
                    SOURCE_DIR          "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/vulkanheaders-src"
                    BINARY_DIR          "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/vulkanheaders-build"
                    CONFIGURE_COMMAND   ""
                    BUILD_COMMAND       ""
                    INSTALL_COMMAND     ""
                    TEST_COMMAND        ""
                    USES_TERMINAL_DOWNLOAD  YES
                    USES_TERMINAL_UPDATE    YES
                    USES_TERMINAL_PATCH     YES
)


