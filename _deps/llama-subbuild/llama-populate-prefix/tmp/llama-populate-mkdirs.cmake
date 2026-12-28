# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix/tmp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix/src/llama-populate-stamp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix/src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix/src/llama-populate-stamp"
)

set(configSubDirs Debug)
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix/src/llama-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-subbuild/llama-populate-prefix/src/llama-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
