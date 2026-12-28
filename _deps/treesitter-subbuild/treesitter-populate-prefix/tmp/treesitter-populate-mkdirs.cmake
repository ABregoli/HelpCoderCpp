# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-build"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix/tmp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix/src/treesitter-populate-stamp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix/src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix/src/treesitter-populate-stamp"
)

set(configSubDirs Debug)
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix/src/treesitter-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesitter-subbuild/treesitter-populate-prefix/src/treesitter-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
