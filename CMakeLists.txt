cmake_minimum_required(VERSION 3.24)
project(GodlessClient VERSION 0.2.0 LANGUAGES CXX RC)
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Build with MSVC x64 (Visual Studio 2022).")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(webview2
  URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40
  DOWNLOAD_NAME webview2.zip
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(webview2)

add_executable(GodlessClient WIN32 src/main.cpp ui/app.rc)
set(GODLESS_MOD_JAR "" CACHE FILEPATH "Built Godless mod jar to embed")
if(GODLESS_MOD_JAR)
  get_filename_component(mod_jar "${GODLESS_MOD_JAR}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")
  if(NOT EXISTS "${mod_jar}")
    message(FATAL_ERROR "GODLESS_MOD_JAR not found: ${mod_jar}")
  endif()
  file(WRITE "${CMAKE_BINARY_DIR}/mod.rc" "102 RCDATA \"${mod_jar}\"\n")
  target_sources(GodlessClient PRIVATE "${CMAKE_BINARY_DIR}/mod.rc")
endif()
target_include_directories(GodlessClient PRIVATE "${webview2_SOURCE_DIR}/build/native/include")
target_compile_definitions(GodlessClient PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(GodlessClient PRIVATE /W4 /utf-8 /permissive-)
target_link_libraries(GodlessClient PRIVATE
  "${webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib"
  winhttp bcrypt ole32 shell32 shlwapi version advapi32 user32 gdi32)

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_compile_options(test_core PRIVATE /W4 /utf-8 /permissive-)
add_test(NAME core COMMAND test_core)
