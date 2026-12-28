# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-build"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix/tmp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix/src/spirv-headers-populate-stamp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix/src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix/src/spirv-headers-populate-stamp"
)

set(configSubDirs Debug)
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix/src/spirv-headers-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-headers-subbuild/spirv-headers-populate-prefix/src/spirv-headers-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
