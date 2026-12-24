# Dipendenze fissate a un commit preciso. Per lavorare offline indicare
# -DFETCHCONTENT_SOURCE_DIR_<NOME>=<cartella> per ciascuna.
include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)

macro(hc_fetch name repo commit)
  FetchContent_Declare(${name} GIT_REPOSITORY https://github.com/${repo}.git GIT_TAG ${commit} GIT_SUBMODULES "" ${ARGN})
endmacro()

hc_fetch(fltk fltk/fltk a9b1113516ffd15fc7602a6d425a317df30f4720)                 # 1.4.5
hc_fetch(spdlog gabime/spdlog 79524ddd08a4ec981b7fea76afd08ee05f83755d)           # 1.17.0
hc_fetch(json nlohmann/json 55f93686c01528224f448c19128836e7df245f72)             # 3.12.0
# SOURCE_SUBDIR inesistente: servono solo i sorgenti, il CMake di questi progetti non viene eseguito.
hc_fetch(httplib yhirose/cpp-httplib 573302761d94ac186b892938e112fec4e337f6da SOURCE_SUBDIR none)       # 0.72.0
hc_fetch(treesitter tree-sitter/tree-sitter a1e07467b9bcfffe154936c496450ef0f7c0e80a SOURCE_SUBDIR none) # 0.27.3
hc_fetch(treesittercpp tree-sitter/tree-sitter-cpp f41e1a044c8a84ea9fa8577fdd2eab92ec96de02 SOURCE_SUBDIR none) # 0.23.4

set(FLTK_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FLUID OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FLTK_OPTIONS OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FORMS OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_GL OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_HTML_DOCS OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_PDF_DOCS OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(FLTK_BACKEND_WAYLAND OFF CACHE BOOL "" FORCE)
set(FLTK_MSVC_RUNTIME_DLL OFF CACHE BOOL "" FORCE)  # stesso runtime statico del programma
set(FLTK_USE_SYSTEM_LIBPNG OFF CACHE BOOL "" FORCE)
set(FLTK_USE_SYSTEM_ZLIB OFF CACHE BOOL "" FORCE)
set(FLTK_USE_SYSTEM_LIBJPEG OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)
if(WIN32)
  set(SPDLOG_WCHAR_FILENAMES ON CACHE BOOL "" FORCE)  # percorsi con caratteri accentati
endif()
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
FetchContent_MakeAvailable(fltk spdlog json httplib treesitter treesittercpp)
include(${CMAKE_CURRENT_LIST_DIR}/Llama.cmake)
# Gli header esterni sono "di sistema": gli avvisi severi riguardano solo il codice del progetto.
foreach(t fltk spdlog nlohmann_json llama ggml ggml-base ggml-cpu)
  get_target_property(dirs ${t} INTERFACE_INCLUDE_DIRECTORIES)
  if(dirs)
    set_target_properties(${t} PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${dirs}")
  endif()
endforeach()

add_library(hc_sqlite STATIC ${PROJECT_SOURCE_DIR}/third_party/sqlite/sqlite3.c)
target_include_directories(hc_sqlite SYSTEM PUBLIC ${PROJECT_SOURCE_DIR}/third_party/sqlite)
target_compile_definitions(hc_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0)

add_library(hc_treesitter STATIC ${treesitter_SOURCE_DIR}/lib/src/lib.c
  ${treesittercpp_SOURCE_DIR}/src/parser.c ${treesittercpp_SOURCE_DIR}/src/scanner.c)
target_include_directories(hc_treesitter SYSTEM PUBLIC ${treesitter_SOURCE_DIR}/lib/include
  PRIVATE ${treesitter_SOURCE_DIR}/lib/src ${treesittercpp_SOURCE_DIR}/src)
set_target_properties(hc_treesitter PROPERTIES C_STANDARD 11)
if(NOT MSVC)
  target_compile_definitions(hc_treesitter PRIVATE _DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
endif()

find_package(Threads REQUIRED)
add_library(hc_httplib INTERFACE)
target_include_directories(hc_httplib SYSTEM INTERFACE ${httplib_SOURCE_DIR})
target_link_libraries(hc_httplib INTERFACE Threads::Threads $<$<PLATFORM_ID:Windows>:ws2_32>)
if(NOT WIN32)
  # Su Windows le API esterne passano da WinHTTP. Altrove serve OpenSSL; senza, restano solo i server di questo computer.
  find_package(OpenSSL)
  if(OPENSSL_FOUND)
    target_compile_definitions(hc_httplib INTERFACE CPPHTTPLIB_OPENSSL_SUPPORT)
    target_link_libraries(hc_httplib INTERFACE OpenSSL::SSL OpenSSL::Crypto)
  endif()
endif()
# Gli avvisi delle librerie esterne non riguardano questo progetto.
foreach(t hc_sqlite hc_treesitter llama ggml ggml-base ggml-cpu)
  target_compile_options(${t} PRIVATE $<$<C_COMPILER_ID:MSVC>:/w /MP> $<$<NOT:$<C_COMPILER_ID:MSVC>>:-w>)
endforeach()
