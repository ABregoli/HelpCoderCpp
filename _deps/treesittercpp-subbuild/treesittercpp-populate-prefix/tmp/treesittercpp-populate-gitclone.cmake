# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

if(EXISTS "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitclone-lastrun.txt" AND EXISTS "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitinfo.txt" AND
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitclone-lastrun.txt" IS_NEWER_THAN "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitinfo.txt")
  message(STATUS
    "Avoiding repeated git clone, stamp file is up to date: "
    "'C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitclone-lastrun.txt'"
  )
  return()
endif()

execute_process(
  COMMAND ${CMAKE_COMMAND} -E rm -rf "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-src"
  RESULT_VARIABLE error_code
)
if(error_code)
  message(FATAL_ERROR "Failed to remove directory: 'C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-src'")
endif()

# try the clone 3 times in case there is an odd git clone issue
set(error_code 1)
set(number_of_tries 0)
while(error_code AND number_of_tries LESS 3)
  execute_process(
    COMMAND "C:/Program Files/Git/cmd/git.exe"
            clone --no-checkout --config "advice.detachedHead=false" "https://github.com/tree-sitter/tree-sitter-cpp.git" "treesittercpp-src"
    WORKING_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps"
    RESULT_VARIABLE error_code
  )
  math(EXPR number_of_tries "${number_of_tries} + 1")
endwhile()
if(number_of_tries GREATER 1)
  message(STATUS "Had to git clone more than once: ${number_of_tries} times.")
endif()
if(error_code)
  message(FATAL_ERROR "Failed to clone repository: 'https://github.com/tree-sitter/tree-sitter-cpp.git'")
endif()

execute_process(
  COMMAND "C:/Program Files/Git/cmd/git.exe"
          checkout "f41e1a044c8a84ea9fa8577fdd2eab92ec96de02" --
  WORKING_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-src"
  RESULT_VARIABLE error_code
)
if(error_code)
  message(FATAL_ERROR "Failed to checkout tag: 'f41e1a044c8a84ea9fa8577fdd2eab92ec96de02'")
endif()

set(init_submodules FALSE)
if(init_submodules)
  execute_process(
    COMMAND "C:/Program Files/Git/cmd/git.exe" 
            submodule update --recursive --init 
    WORKING_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-src"
    RESULT_VARIABLE error_code
  )
endif()
if(error_code)
  message(FATAL_ERROR "Failed to update submodules in: 'C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-src'")
endif()

# Complete success, update the script-last-run stamp file:
#
execute_process(
  COMMAND ${CMAKE_COMMAND} -E copy "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitinfo.txt" "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitclone-lastrun.txt"
  RESULT_VARIABLE error_code
)
if(error_code)
  message(FATAL_ERROR "Failed to copy script-last-run stamp file: 'C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/treesittercpp-subbuild/treesittercpp-populate-prefix/src/treesittercpp-populate-stamp/treesittercpp-populate-gitclone-lastrun.txt'")
endif()
