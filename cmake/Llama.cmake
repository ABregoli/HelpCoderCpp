# llama.cpp, collegato staticamente: il modello GGUF si carica dentro il programma, senza llama-server.
#   HC_GPU=AUTO    Vulkan se in compilazione ci sono Vulkan SDK e Python 3, altrimenti solo processore
#   HC_GPU=VULKAN  schede NVIDIA, AMD e Intel      HC_GPU=CUDA  schede NVIDIA, richiede il CUDA Toolkit
#   HC_GPU=OFF     solo processore
set(HC_GPU AUTO CACHE STRING "Scheda grafica per il modello AI: AUTO, VULKAN, CUDA o OFF")
set_property(CACHE HC_GPU PROPERTY STRINGS AUTO VULKAN CUDA OFF)
set(HC_LLAMA_TAG b13623)
set(HC_LLAMA_COMMIT 471dec17aa82b05bf1e5d553cf85e8d2ff6bcab5)

set(hc_gpu ${HC_GPU})
if(hc_gpu STREQUAL "AUTO")
  # Python 3 serve a llama.cpp per compilare Shaderc, il compilatore degli shader.
  find_package(Vulkan QUIET)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Vulkan_FOUND AND Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING)
    set(hc_gpu VULKAN)
  else()
    set(hc_gpu OFF)
  endif()
endif()
foreach(gpu VULKAN CUDA)
  if(hc_gpu STREQUAL gpu)
    set(GGML_${gpu} ON CACHE BOOL "" FORCE)
  else()
    set(GGML_${gpu} OFF CACHE BOOL "" FORCE)
  endif()
endforeach()
if(hc_gpu STREQUAL "OFF")
  message(STATUS "Modello AI: solo processore. Per la scheda grafica installa Vulkan SDK e Python 3 (vedi README)")
else()
  message(STATUS "Modello AI: scheda grafica con ${hc_gpu}")
endif()

foreach(part COMMON TESTS TOOLS EXAMPLES SERVER APP)
  set(LLAMA_BUILD_${part} OFF CACHE BOOL "" FORCE)
endforeach()
set(LLAMA_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "" FORCE)  # niente vcomp140.dll accanto al programma
set(GGML_CCACHE OFF CACHE BOOL "" FORCE)

FetchContent_Declare(llama DOWNLOAD_COMMAND ${CMAKE_COMMAND} -DREPO=https://github.com/ggml-org/llama.cpp.git
  -DTAG=${HC_LLAMA_TAG} -DCOMMIT=${HC_LLAMA_COMMIT} -DDIR=<SOURCE_DIR> -P ${CMAKE_CURRENT_LIST_DIR}/CloneAtTag.cmake)
# llama.cpp è scritto in C++17: con C++20 MSVC rifiuta i suoi letterali u8.
set(CMAKE_CXX_STANDARD 17)
FetchContent_MakeAvailable(llama)
set(CMAKE_CXX_STANDARD 20)
# Si compila solo ciò che serve al programma.
set_property(DIRECTORY ${llama_SOURCE_DIR} PROPERTY EXCLUDE_FROM_ALL TRUE)
