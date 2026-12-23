cmake_minimum_required(VERSION 3.16)
project(edgehtml_shell_recon VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(EDGEHTML_WITH_CHAKRA "Embed the ChakraCore JavaScript engine" ON)
set(EDGEHTML_CHAKRA_ROOT "" CACHE PATH
  "ChakraCore distribution root containing include/ and lib/")

if(EDGEHTML_WITH_CHAKRA)
  find_path(EDGEHTML_CHAKRA_INCLUDE_DIR ChakraCore.h
    HINTS "${EDGEHTML_CHAKRA_ROOT}" ENV CHAKRACORE_ROOT
    PATH_SUFFIXES include)
  find_library(EDGEHTML_CHAKRA_LIBRARY NAMES ChakraCore
    HINTS "${EDGEHTML_CHAKRA_ROOT}" ENV CHAKRACORE_ROOT
    PATH_SUFFIXES lib)
  if(NOT EDGEHTML_CHAKRA_INCLUDE_DIR OR NOT EDGEHTML_CHAKRA_LIBRARY)
    message(FATAL_ERROR
      "ChakraCore not found. Pass -DEDGEHTML_CHAKRA_ROOT=/path/to/ChakraCoreFiles "
      "(containing include/ChakraCore.h and lib/libChakraCore.so), or configure with "
      "-DEDGEHTML_WITH_CHAKRA=OFF.")
  endif()
endif()

option(EDGEHTML_WITH_RESOURCES "Enable HTTP(S), PNG, JPEG and WebP backends" ON)
if(EDGEHTML_WITH_RESOURCES)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(RESOURCE_CODECS REQUIRED IMPORTED_TARGET
    libcurl>=7.85 libpng libjpeg libwebp libwebpdemux)
endif()

add_library(edgehtml_recon STATIC
  lib/types.cpp
  lib/uri.cpp
  lib/command_line.cpp
  lib/activation_args.cpp
  lib/protocol_args.cpp
  lib/url_utils.cpp
  lib/policy.cpp
  lib/reader_theme.cpp
  lib/js_runtime.cpp
  lib/color_tables.cpp
  lib/color_value.cpp
  lib/atom_table.cpp
  lib/html_tokenizer.cpp
  lib/css_tokenizer.cpp
  lib/css_parser.cpp
  lib/dom.cpp
  lib/form.cpp
  lib/csp.cpp
  lib/html_parser.cpp
  lib/markup_version.cpp
  lib/style.cpp
  lib/font.cpp
  lib/system_fonts.cpp
  lib/layout.cpp
  lib/render.cpp
  lib/page.cpp
  lib/page_script.cpp
  lib/local_page_script.cpp
  lib/browser_tab.cpp
  lib/browser_worker.cpp
  lib/content_process.cpp
  lib/sandbox_wire.cpp
  lib/image.cpp
  lib/net.cpp
)
if(EDGEHTML_WITH_RESOURCES)
  target_compile_definitions(edgehtml_recon PUBLIC EDGEHTML_HAVE_LIBCURL
    EDGEHTML_HAVE_LIBPNG EDGEHTML_HAVE_LIBJPEG EDGEHTML_HAVE_LIBWEBP
    EDGEHTML_HAVE_LIBWEBPDEMUX)
  target_link_libraries(edgehtml_recon PRIVATE PkgConfig::RESOURCE_CODECS)
endif()
option(EDGEHTML_WITH_SYSTEM_FONTS "Use Fontconfig, HarfBuzz and FreeType for text" ${UNIX})
if(EDGEHTML_WITH_SYSTEM_FONTS)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SYSTEM_FONTS REQUIRED IMPORTED_TARGET fontconfig harfbuzz freetype2)
  target_compile_definitions(edgehtml_recon PUBLIC EDGEHTML_HAVE_SYSTEM_FONTS=1)
  target_link_libraries(edgehtml_recon PRIVATE PkgConfig::SYSTEM_FONTS)
endif()
target_include_directories(edgehtml_recon PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
find_package(Threads REQUIRED)
target_link_libraries(edgehtml_recon PRIVATE Threads::Threads)

if(EDGEHTML_WITH_CHAKRA)
  target_compile_definitions(edgehtml_recon PUBLIC EDGEHTML_HAVE_CHAKRA=1)
  target_include_directories(edgehtml_recon SYSTEM PRIVATE ${EDGEHTML_CHAKRA_INCLUDE_DIR})
  target_link_libraries(edgehtml_recon PUBLIC ${EDGEHTML_CHAKRA_LIBRARY})
endif()

if(MSVC)
  target_compile_options(edgehtml_recon PRIVATE /W4 /utf-8)
else()
  target_compile_options(edgehtml_recon PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(EDGEHTML_WITH_DESKTOP "Build the GTK3 desktop browser window" ${UNIX})
option(EDGEHTML_WITH_REMOTE_INTERPRETER "Build the opt-in QuickJS-NG content helper" ${EDGEHTML_WITH_DESKTOP})
set(EDGEHTML_QUICKJS_ROOT "" CACHE PATH "Alternate QuickJS-NG installation prefix")
option(EDGEHTML_BUNDLE_QUICKJS "Install the selected QuickJS-NG runtime privately" OFF)
add_executable(edgehtml-recon tools/edgehtml_recon.cpp tools/browser_window.cpp)
target_link_libraries(edgehtml-recon PRIVATE edgehtml_recon)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
  include(CheckCXXSymbolExists)
  check_cxx_symbol_exists(posix_spawn_file_actions_addclosefrom_np "spawn.h" EDGEHTML_HAS_SPAWN_CLOSEFROM)
  check_cxx_symbol_exists(SYS_pidfd_open "sys/syscall.h" EDGEHTML_HAS_PIDFD)
  if(EDGEHTML_HAS_SPAWN_CLOSEFROM AND EDGEHTML_HAS_PIDFD)
    target_compile_definitions(edgehtml_recon PRIVATE EDGEHTML_HAVE_CONTENT_SANDBOX=1)
    add_executable(msedge-content tools/sandbox_content.cpp)
    target_link_libraries(msedge-content PRIVATE edgehtml_recon)
    add_dependencies(edgehtml-recon msedge-content)
    # The default static helper does not link or initialize ChakraCore.
    target_link_options(msedge-content PRIVATE LINKER:--as-needed)
    set_target_properties(msedge-content PROPERTIES SKIP_BUILD_RPATH TRUE)
    install(TARGETS msedge-content RUNTIME DESTINATION lib/msedge+)
    if(EDGEHTML_WITH_REMOTE_INTERPRETER)
      find_package(qjs CONFIG REQUIRED HINTS "${EDGEHTML_QUICKJS_ROOT}")
      target_compile_definitions(edgehtml_recon PRIVATE EDGEHTML_HAVE_REMOTE_INTERPRETER=1)
      if(EDGEHTML_BUNDLE_QUICKJS)
        target_compile_definitions(edgehtml_recon PRIVATE
          EDGEHTML_QUICKJS_BUNDLE_PATH="$<TARGET_FILE:qjs>"
          EDGEHTML_QUICKJS_SONAME="$<TARGET_SONAME_FILE_NAME:qjs>")
        install(FILES "$<TARGET_FILE:qjs>" DESTINATION lib/msedge+
          RENAME "$<TARGET_SONAME_FILE_NAME:qjs>")
        set(_qjs_license_prefix "${EDGEHTML_QUICKJS_ROOT}")
        if(NOT _qjs_license_prefix)
          set(_qjs_license_prefix /usr)
        endif()
        find_file(EDGEHTML_QUICKJS_LICENSE LICENSE PATHS "${_qjs_license_prefix}"
          PATH_SUFFIXES share/licenses/quickjs-ng share/doc/quickjs NO_DEFAULT_PATH)
        if(NOT EDGEHTML_QUICKJS_LICENSE)
          message(FATAL_ERROR "A QuickJS-NG license file is required when bundling the runtime")
        endif()
        install(FILES "${EDGEHTML_QUICKJS_LICENSE}" DESTINATION share/licenses/msedge+
          RENAME QuickJS-NG-LICENSE)
      endif()
      add_executable(msedge-script-content tools/sandbox_content.cpp tools/sandbox_script_runtime.cpp)
      target_compile_definitions(msedge-script-content PRIVATE EDGEHTML_CONTENT_SCRIPT_HELPER=1)
      target_link_libraries(msedge-script-content PRIVATE edgehtml_recon qjs)
      target_link_options(msedge-script-content PRIVATE LINKER:--as-needed)
      set_target_properties(msedge-script-content PROPERTIES SKIP_BUILD_RPATH TRUE)
      add_dependencies(edgehtml-recon msedge-script-content)
      install(TARGETS msedge-script-content RUNTIME DESTINATION lib/msedge+)
    endif()
  endif()
endif()
if(EDGEHTML_WITH_DESKTOP)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
  target_compile_definitions(edgehtml-recon PRIVATE EDGEHTML_HAVE_DESKTOP=1)
  target_link_libraries(edgehtml-recon PRIVATE PkgConfig::GTK3)
  install(FILES data/msedge+.desktop DESTINATION share/applications)
  install(FILES data/msedge+.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()
set_target_properties(edgehtml-recon PROPERTIES OUTPUT_NAME "msedge+")
install(TARGETS edgehtml-recon RUNTIME DESTINATION bin)
install(FILES LICENSE DESTINATION share/licenses/msedge+)
install(FILES README.md docs/EVIDENCE.md DESTINATION share/doc/msedge+)
install(FILES examples/local-script.html DESTINATION share/doc/msedge+/examples)

enable_testing()
add_executable(edgehtml_recon_tests tests/test_main.cpp)
target_link_libraries(edgehtml_recon_tests PRIVATE edgehtml_recon)
add_test(NAME edgehtml_recon_tests COMMAND edgehtml_recon_tests)

option(EDGEHTML_TEST_SANDBOX "Test the HTTP resource broker with Bubblewrap and loopback" OFF)
if(EDGEHTML_TEST_SANDBOX)
  if(NOT TARGET msedge-content OR NOT EDGEHTML_WITH_RESOURCES)
    message(FATAL_ERROR "Sandbox integration tests need the content helper and HTTP backends")
  endif()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_executable(msedge_sandbox_tab_test tests/sandbox_tab.cpp)
  target_link_libraries(msedge_sandbox_tab_test PRIVATE edgehtml_recon)
  add_dependencies(msedge_sandbox_tab_test msedge-content)
  if(TARGET msedge-script-content)
    add_dependencies(msedge_sandbox_tab_test msedge-script-content)
  endif()
  add_test(NAME msedge_sandbox_broker
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/sandbox_broker.py
            $<TARGET_FILE:edgehtml-recon> $<TARGET_FILE:msedge_sandbox_tab_test>
            $<TARGET_EXISTS:msedge-script-content>)
  set_tests_properties(msedge_sandbox_broker PROPERTIES TIMEOUT 45
    ENVIRONMENT "NO_PROXY=127.0.0.1,127.0.0.2;no_proxy=127.0.0.1,127.0.0.2")
endif()

if(EDGEHTML_WITH_CHAKRA)
  get_filename_component(_chakra_lib_dir "${EDGEHTML_CHAKRA_LIBRARY}" DIRECTORY)
  set_target_properties(edgehtml-recon edgehtml_recon_tests PROPERTIES
    BUILD_RPATH "$ORIGIN/../lib/msedge+;${_chakra_lib_dir}")
  set_target_properties(edgehtml-recon PROPERTIES
    INSTALL_RPATH "$ORIGIN/../lib/msedge+")
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    get_filename_component(_chakra_real_library "${EDGEHTML_CHAKRA_LIBRARY}" REALPATH)
    install(FILES "${_chakra_real_library}" DESTINATION lib/msedge+ RENAME libChakraCore.so)
    install(FILES "${_chakra_lib_dir}/../LICENSE" DESTINATION share/licenses/msedge+
      RENAME ChakraCore-LICENSE OPTIONAL)
  endif()
endif()
