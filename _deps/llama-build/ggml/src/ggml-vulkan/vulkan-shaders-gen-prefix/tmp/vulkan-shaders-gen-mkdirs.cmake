# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION 3.5)

file(MAKE_DIRECTORY
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-src/ggml/src/ggml-vulkan/vulkan-shaders"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/gen"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix/tmp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix/src/vulkan-shaders-gen-stamp"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix/src"
  "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix/src/vulkan-shaders-gen-stamp"
)

set(configSubDirs Debug;Release;MinSizeRel;RelWithDebInfo)
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix/src/vulkan-shaders-gen-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "C:/AB_Project/Software/Help coder cpp/HelpCoderCpp/_deps/llama-build/ggml/src/ggml-vulkan/vulkan-shaders-gen-prefix/src/vulkan-shaders-gen-stamp${cfgdir}") # cfgdir has leading slash
endif()
