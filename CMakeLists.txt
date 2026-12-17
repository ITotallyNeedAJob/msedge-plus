cmake_minimum_required(VERSION 3.16)
project(edgehtml_shell_recon VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(edgehtml_recon STATIC
  src/types.cpp
  src/uri.cpp
  src/command_line.cpp
  src/activation_args.cpp
  src/protocol_args.cpp
  src/url_utils.cpp
  src/policy.cpp
  src/reader_theme.cpp
)
target_include_directories(edgehtml_recon PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(MSVC)
  target_compile_options(edgehtml_recon PRIVATE /W4 /utf-8)
else()
  target_compile_options(edgehtml_recon PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(edgehtml-recon tools/edgehtml_recon.cpp)
target_link_libraries(edgehtml-recon PRIVATE edgehtml_recon)

enable_testing()
add_executable(edgehtml_recon_tests tests/test_main.cpp)
target_link_libraries(edgehtml_recon_tests PRIVATE edgehtml_recon)
add_test(NAME edgehtml_recon_tests COMMAND edgehtml_recon_tests)
