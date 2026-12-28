# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-build"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix/tmp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix/src/spirv-tools-populate-stamp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix/src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix/src/spirv-tools-populate-stamp"
)

set(configSubDirs Debug)
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix/src/spirv-tools-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/vk-shaderc/_deps/spirv-tools-subbuild/spirv-tools-populate-prefix/src/spirv-tools-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
