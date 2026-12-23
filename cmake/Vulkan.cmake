# Tutto ciò che serve a compilare il supporto Vulkan di llama.cpp, senza installare nulla sul computer:
# - gli header di Khronos, a una versione fissa;
# - src/ai/vulkan/loader.cpp al posto di vulkan-1.lib: il programma si avvia anche dove il driver non c'è;
# - su Windows, se manca, una copia di Python 3 usata solo in compilazione da Shaderc, il compilatore degli shader.
# Se Python non si può avere, hc_vulkan_ready resta falsa.
set(hc_vulkan_ready OFF)
find_package(Python3 3.8 QUIET COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND AND CMAKE_HOST_WIN32 AND CMAKE_HOST_SYSTEM_PROCESSOR STREQUAL "AMD64")
  # Pacchetto ufficiale della Python Software Foundation su NuGet.
  FetchContent_Declare(python URL https://api.nuget.org/v3-flatcontainer/python/3.13.9/python.3.13.9.nupkg
    URL_HASH SHA256=ea7541c98f77b6f344460b88db6e677573069979bcbf0ba18747cc2c125aba25
    DOWNLOAD_NAME python.zip SOURCE_SUBDIR none)
  FetchContent_MakeAvailable(python)
  set(Python3_EXECUTABLE ${python_SOURCE_DIR}/tools/python.exe)
  if(EXISTS ${Python3_EXECUTABLE})
    set(Python3_Interpreter_FOUND ON)
  endif()
endif()
if(Python3_Interpreter_FOUND)
  FetchContent_Declare(vulkanheaders DOWNLOAD_COMMAND ${CMAKE_COMMAND} -DREPO=https://github.com/KhronosGroup/Vulkan-Headers.git
    -DTAG=vulkan-sdk-1.4.363.0 -DCOMMIT=6802bb4733b63ed5efd3adb308a6c885ef180ea1 -DDIR=<SOURCE_DIR>
    -P ${CMAKE_CURRENT_LIST_DIR}/CloneAtTag.cmake SOURCE_SUBDIR none)
  FetchContent_MakeAvailable(vulkanheaders)
  # llama.cpp chiama find_package(Vulkan): trova questi valori al posto di un SDK.
  add_library(hc_vulkan STATIC ${PROJECT_SOURCE_DIR}/src/ai/vulkan/loader.cpp)
  target_include_directories(hc_vulkan SYSTEM PUBLIC ${vulkanheaders_SOURCE_DIR}/include)
  target_link_libraries(hc_vulkan PRIVATE ${CMAKE_DL_LIBS})
  add_library(Vulkan::Vulkan ALIAS hc_vulkan)
  set(Vulkan_INCLUDE_DIR ${vulkanheaders_SOURCE_DIR}/include CACHE PATH "" FORCE)
  set(Vulkan_LIBRARY hc_vulkan CACHE STRING "" FORCE)
  # Shaderc si compila in un progetto a parte, che riceve solo le variabili elencate qui.
  set(Python_EXECUTABLE ${Python3_EXECUTABLE})
  list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES Python_EXECUTABLE Python3_EXECUTABLE)
  if(MSVC)
    # Senza /MP quel progetto usa un solo processore: molti minuti in più.
    string(APPEND CMAKE_C_FLAGS " /MP")
    string(APPEND CMAKE_CXX_FLAGS " /MP")
  endif()
  set(hc_vulkan_ready ON)
endif()
