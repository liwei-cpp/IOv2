# IOv2 -- the test suite: one per-feature suite and CTest test per source-holding
# directory.
#
# The library itself is header-only and needs no build system; the root
# CMakeLists.txt owns the packaging (install, the optional libiov2, pkg-config
# files and the CMake package) and nothing else. This project builds only the
# tests and is a separate one, rooted here: configure it from this directory. Its
# build trees still land in the repository's build/; see CMakePresets.json.
#
# test/Makefile linked everything into seven executables, one per top-level
# directory, each driven by a hand-written main() that called its tests in a
# fixed order. That was too coarse to work with: a single failure meant
# re-running hundreds of unrelated tests, and there was no way to ask for just
# the monetary facet or just ostream::seek.
#
# The suites here are those same tests, regrouped by the directory that holds
# them. Every suite is GoogleTest now, so the cases register themselves and
# there is no order left to preserve; the partition is simply "one suite per
# directory that directly holds a .cpp", computed below rather than recorded in
# a manifest.

cmake_minimum_required(VERSION 3.25)

project(IOv2
    VERSION 2.0.0
    DESCRIPTION "C++23 I/O and localization library"
    HOMEPAGE_URL "https://github.com/liwei-cpp/IOv2"
    LANGUAGES CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR
      "In-source builds are not supported: they would recreate the obj_*/bin_* clutter "
      "in the source tree that moving to CMake removed. Configure into a separate "
      "directory, e.g. cmake --preset gcc-release")
endif()

# The repository, of which this project is the test/ directory: the library's
# include/ is found from here. Normalized, so compile commands carry no "/..".
cmake_path(GET PROJECT_SOURCE_DIR PARENT_PATH IOV2_REPO_ROOT)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake")

# Compile commands are how the installed-* consumer modes are audited for
# source-tree header leakage, so they are always generated.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Must precede include(CTest): that is what writes these into
# DartConfiguration.tcl, where `ctest -T memcheck` reads them. The three options
# are the ones test/Makefile's valgrind target passed.
#
# These apply to every test. The one option that must not is --fair-sched=yes,
# which only the concur module's suites need; it is passed through VALGRIND_OPTS
# on those tests alone, below.
find_program(MEMORYCHECK_COMMAND valgrind)
set(MEMORYCHECK_COMMAND_OPTIONS
    "--error-exitcode=1 --leak-check=full --max-stackframe=6000000")

include(CTest)

include(IOv2TestOptions)
include(IOv2GoogleTest)

# One suite per directory that directly holds a source. Deriving it here is what
# makes a new directory a new suite with no other edit, and makes it impossible
# for a source to belong to no suite -- the two ways the split used to lose
# tests silently while staying green.
file(GLOB_RECURSE IOV2_TEST_ALL_SOURCES CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
# A plugins/ directory holds modules a suite dlopens, a libs/ directory shared
# libraries it links and a helpers/ directory programs it starts, not tests of
# their own, and cmake/ holds the main() every suite links.
list(FILTER IOV2_TEST_ALL_SOURCES EXCLUDE REGEX "/(plugins|libs|helpers)/")
set(IOV2_TEST_MAIN "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gtest_main.cpp")
list(REMOVE_ITEM IOV2_TEST_ALL_SOURCES "${IOV2_TEST_MAIN}")
if(NOT IOV2_TEST_ALL_SOURCES)
  message(FATAL_ERROR "No test sources found under ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# Every source is built on every platform. A test of what only some platforms
# have says where it runs with support/platform_macros.h, #if inside its TEST(),
# and skips on the rest with the reason, so every platform reports the same list
# of tests and one that holds on two platforms of three is written once. Tests
# used to sit in posix/, linux/, macos/ and windows/ subdirectories built on their
# platform alone, which could say neither.
set(IOV2_TEST_SUITE_DIRS "")
foreach(source IN LISTS IOV2_TEST_ALL_SOURCES)
  get_filename_component(source_dir "${source}" DIRECTORY)
  file(RELATIVE_PATH source_dir "${CMAKE_CURRENT_SOURCE_DIR}" "${source_dir}")
  list(APPEND IOV2_TEST_SUITE_DIRS "${source_dir}")
endforeach()
list(REMOVE_DUPLICATES IOV2_TEST_SUITE_DIRS)
list(SORT IOV2_TEST_SUITE_DIRS)

set(IOV2_TEST_BIN_DIR "${CMAKE_CURRENT_BINARY_DIR}/bin")

file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/IOv2TestResources"
     DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")

foreach(suite_dir IN LISTS IOV2_TEST_SUITE_DIRS)
  string(REPLACE "/" "_" suite_slug "${suite_dir}")
  string(REPLACE "/" "." IOV2_SUITE_NAME "${suite_dir}")
  set(target "test_${suite_slug}")

  # Not GLOB_RECURSE: a nested directory is a suite of its own, and compiling it
  # into its parent as well would run those tests twice.
  file(GLOB suite_sources CONFIGURE_DEPENDS
       "${CMAKE_CURRENT_SOURCE_DIR}/${suite_dir}/*.cpp")

  add_executable(${target} "${IOV2_TEST_MAIN}" ${suite_sources})

  target_link_libraries(${target} PRIVATE
      iov2_test_subject iov2_test_options iov2_test_thirdparty iov2_test_gtest)

  # -I../include then -I., in that order, exactly as the Makefile passes them.
  # The second is what makes <support/file_guard.h> and friends resolve.
  target_include_directories(${target} PRIVATE
      ${IOV2_TEST_SUBJECT_INCLUDE_DIRS}
      "${CMAKE_CURRENT_SOURCE_DIR}")

  set_target_properties(${target} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")

  # A private working directory per suite. Under the Makefile the seven binaries
  # run one after another from test/, so the temporary files and stdio
  # redirection that at least 38 sources set up cannot collide. CTest may run
  # them concurrently, so the isolation has to be explicit.
  set(suite_work_dir "${CMAKE_CURRENT_BINARY_DIR}/work/${suite_slug}")
  file(MAKE_DIRECTORY "${suite_work_dir}")

  add_test(NAME ${IOV2_SUITE_NAME} COMMAND ${target})

  # The module label keeps the old per-executable grouping addressable: `-L io`
  # still selects everything test_io used to run.
  string(REGEX REPLACE "/.*" "" suite_module "${suite_dir}")
  set(suite_labels "all;${suite_module}")
  set(suite_environment "")
  if(suite_module STREQUAL "concur")
    list(APPEND suite_labels "thread")
    # Valgrind runs one thread at a time and by default hands the turn over only
    # every ~100k basic blocks, so a thread spinning on another one burns whole
    # quanta doing nothing. This is the only module with threads to starve, and
    # measurably so: in one CI run concur took 42s under gcc and 862s under clang
    # against a 0.16s uninstrumented run, where every other suite lands near 30x.
    #
    # VALGRIND_OPTS is the per-test hook. MEMORYCHECK_COMMAND_OPTIONS applies to
    # the whole run, but valgrind reads this variable itself, and CTest can set it
    # on one test.
    list(APPEND suite_environment "VALGRIND_OPTS=--fair-sched=yes")
  endif()
  # Clang's coverage writes each process's counts where LLVM_PROFILE_FILE says
  # (IOv2TestOptions.cmake). One file per process, named for its suite: the
  # death tests and forked children are processes too, and a pid can come back
  # within a run. Not %m's shared pool, which every process of a binary merges
  # into: the partial-write tests run under an RLIMIT_FSIZE that cuts a profile
  # off after a few bytes, and that would ruin the pool along with it.
  if(IOV2_TEST_MODE STREQUAL "coverage" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    list(APPEND suite_environment
        "LLVM_PROFILE_FILE=${CMAKE_CURRENT_BINARY_DIR}/profiles/${suite_slug}-%p.profraw")
  endif()

  set_tests_properties(${IOV2_SUITE_NAME} PROPERTIES
      LABELS "${suite_labels}"
      WORKING_DIRECTORY "${suite_work_dir}")
  if(suite_environment)
    set_tests_properties(${IOV2_SUITE_NAME} PROPERTIES
        ENVIRONMENT "${suite_environment}")
  endif()
  # Where vcpkg's DLLs are (see IOv2TestOptions.cmake); outside CTest, put the
  # same directory on PATH to run a suite by hand.
  if(IOV2_TEST_DLL_DIR)
    set_tests_properties(${IOV2_SUITE_NAME} PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${IOV2_TEST_DLL_DIR}")
  endif()
endforeach()

# One suite injects a failure at link time with the GNU/ELF linker's --wrap: fd 0
# closed between read() and poll(). Elsewhere the macro stays undefined and the
# tests skip themselves.
if(UNIX AND NOT APPLE AND CMAKE_SIZEOF_VOID_P EQUAL 8)
  target_link_options(test_device_std_device_poll_error PRIVATE "LINKER:--wrap=read")
  target_compile_definitions(test_device_std_device_poll_error PRIVATE IOV2_TEST_WRAP_READ=1)
endif()

# support/plugin.h uses dlopen's RTLD_NOLOAD, a Darwin extension that the
# _POSIX_C_SOURCE every test is built with hides. Only the plugin suites and their
# plugins see it; the rest compile the headers as a user does.
set(IOV2_TEST_PLUGIN_DEFS $<$<PLATFORM_ID:Darwin>:_DARWIN_C_SOURCE>)

# The plugin is unloadable only if g++ does not make its inline variables
# STB_GNU_UNIQUE; the test asserts it is still resident after dlclose.
if(IOV2_TEST_CONSUMER STREQUAL "installed-shared")
  add_library(test_plugin_cout_number MODULE
      "${CMAKE_CURRENT_SOURCE_DIR}/io/objects/plugin_unload/plugins/test_plugin_cout_number.cpp")
  target_link_libraries(test_plugin_cout_number PRIVATE iov2_test_subject iov2_test_options)
  target_include_directories(test_plugin_cout_number PRIVATE
      ${IOV2_TEST_SUBJECT_INCLUDE_DIRS} "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(test_plugin_cout_number PRIVATE ${IOV2_TEST_PLUGIN_DEFS})
  target_compile_options(test_plugin_cout_number PRIVATE
      $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
  set_target_properties(test_plugin_cout_number PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_dependencies(test_io_objects_plugin_unload test_plugin_cout_number)
  target_link_libraries(test_io_objects_plugin_unload PRIVATE ${CMAKE_DL_LIBS})
  target_compile_definitions(test_io_objects_plugin_unload PRIVATE
      IOV2_TEST_UNLOAD_PLUGIN="$<TARGET_FILE:test_plugin_cout_number>"
      ${IOV2_TEST_PLUGIN_DEFS})
endif()

# Hidden variables keep the plugin's inline variables its own, as every module's are on
# Windows: the process-wide state it reaches has to come from libiov2. Built as
# iov2_export.h tells a module that hides its symbols to be: functions and variables
# hidden, types not, so their type_info still compares equal to the host's.
if(IOV2_TEST_CONSUMER STREQUAL "installed-shared")
  add_library(test_plugin_shared_state MODULE
      "${CMAKE_CURRENT_SOURCE_DIR}/io/objects/shared_state/plugins/test_plugin_shared_state.cpp")
  target_link_libraries(test_plugin_shared_state PRIVATE iov2_test_subject iov2_test_options)
  target_include_directories(test_plugin_shared_state PRIVATE
      ${IOV2_TEST_SUBJECT_INCLUDE_DIRS} "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(test_plugin_shared_state PRIVATE ${IOV2_TEST_PLUGIN_DEFS})
  if(NOT MSVC)
    target_compile_options(test_plugin_shared_state PRIVATE -fvisibility-ms-compat)
  endif()
  set_target_properties(test_plugin_shared_state PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_dependencies(test_io_objects_shared_state test_plugin_shared_state)
  target_link_libraries(test_io_objects_shared_state PRIVATE ${CMAKE_DL_LIBS})
  target_compile_definitions(test_io_objects_shared_state PRIVATE
      IOV2_TEST_SHARED_STATE_PLUGIN="$<TARGET_FILE:test_plugin_shared_state>"
      ${IOV2_TEST_PLUGIN_DEFS})
endif()

# A module in header-only mode registers copyable_mutex's fork child handler as it loads; the
# suite closes it, checks the pin kept it loaded, and forks. Built without IOV2_TEST_PLUGIN_DEFS,
# under the bare _POSIX_C_SOURCE a user's build has, and under g++ with -fno-gnu-unique, so that
# nothing but the pin keeps glibc from unloading it. Neither
# for the installed-shared consumer, whose modules iov2_export.h pins (see plugin_unload), nor
# on Windows, which has no fork().
if(NOT WIN32 AND NOT IOV2_TEST_CONSUMER STREQUAL "installed-shared")
  add_library(test_plugin_fork_handler MODULE
      "${CMAKE_CURRENT_SOURCE_DIR}/common/fork_unload/plugins/test_plugin_fork_handler.cpp")
  target_link_libraries(test_plugin_fork_handler PRIVATE iov2_test_subject iov2_test_options)
  target_include_directories(test_plugin_fork_handler PRIVATE ${IOV2_TEST_SUBJECT_INCLUDE_DIRS})
  target_compile_options(test_plugin_fork_handler PRIVATE
      $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
  set_target_properties(test_plugin_fork_handler PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_dependencies(test_common_fork_unload test_plugin_fork_handler)
  target_link_libraries(test_common_fork_unload PRIVATE ${CMAKE_DL_LIBS})
  target_compile_definitions(test_common_fork_unload PRIVATE
      IOV2_TEST_FORK_PLUGIN="$<TARGET_FILE:test_plugin_fork_handler>"
      ${IOV2_TEST_PLUGIN_DEFS})

  # arm64e signs function pointers, and the pin has to look past the signature. An arm64
  # process cannot load an arm64e module, so the suite starts an arm64e host on an arm64e
  # copy of the plugin. Only where arm64e programs of a third party run (macOS 26 runs them
  # without a boot argument), and not under the sanitizers, untried on arm64e.
  if(APPLE AND CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64"
     AND IOV2_TEST_MODE MATCHES "^(release|debug)$")
    try_run(iov2_arm64e_runs iov2_arm64e_builds
        SOURCE_FROM_CONTENT arm64e_runs.cpp "int main() { return 0; }\n"
        CMAKE_FLAGS -DCMAKE_OSX_ARCHITECTURES=arm64e
        NO_CACHE)
    if(iov2_arm64e_builds AND iov2_arm64e_runs EQUAL 0)
      add_library(test_plugin_fork_handler_arm64e MODULE
          "${CMAKE_CURRENT_SOURCE_DIR}/common/fork_unload/plugins/test_plugin_fork_handler.cpp")
      target_link_libraries(test_plugin_fork_handler_arm64e PRIVATE
          iov2_test_subject iov2_test_options)
      target_include_directories(test_plugin_fork_handler_arm64e PRIVATE
          ${IOV2_TEST_SUBJECT_INCLUDE_DIRS})
      set_target_properties(test_plugin_fork_handler_arm64e PROPERTIES
          OSX_ARCHITECTURES arm64e
          LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
      add_executable(test_fork_host_arm64e
          "${CMAKE_CURRENT_SOURCE_DIR}/common/fork_unload/helpers/test_fork_host.cpp")
      target_link_libraries(test_fork_host_arm64e PRIVATE iov2_test_options ${CMAKE_DL_LIBS})
      target_include_directories(test_fork_host_arm64e PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
      target_compile_definitions(test_fork_host_arm64e PRIVATE ${IOV2_TEST_PLUGIN_DEFS})
      set_target_properties(test_fork_host_arm64e PROPERTIES
          OSX_ARCHITECTURES arm64e
          RUNTIME_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
      add_dependencies(test_common_fork_unload
          test_plugin_fork_handler_arm64e test_fork_host_arm64e)
      target_compile_definitions(test_common_fork_unload PRIVATE
          IOV2_TEST_FORK_ARM64E_HOST="$<TARGET_FILE:test_fork_host_arm64e>"
          IOV2_TEST_FORK_ARM64E_PLUGIN="$<TARGET_FILE:test_plugin_fork_handler_arm64e>")
    endif()
  endif()
endif()

# In shared mode the library registers the fork handlers too, and has to pin itself: a plugin
# that includes only headers iov2_export.h is not among is not pinned, and closing it would
# unload the library with it. The suite links the library, so a host that does not loads the
# plugin. A g++-built libiov2.so stays loaded anyway, for its STB_GNU_UNIQUE symbols; one built
# by clang, and macOS's, does not. --no-as-needed: the plugin uses no symbol of the library.
if(NOT WIN32 AND IOV2_TEST_CONSUMER STREQUAL "installed-shared")
  add_library(test_plugin_device_only MODULE
      "${CMAKE_CURRENT_SOURCE_DIR}/common/fork_unload/plugins/test_plugin_device_only.cpp")
  target_link_libraries(test_plugin_device_only PRIVATE iov2_test_subject iov2_test_options)
  target_include_directories(test_plugin_device_only PRIVATE ${IOV2_TEST_SUBJECT_INCLUDE_DIRS})
  target_compile_options(test_plugin_device_only PRIVATE
      $<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>)
  target_link_options(test_plugin_device_only PRIVATE
      $<$<NOT:$<PLATFORM_ID:Darwin>>:LINKER:--no-as-needed>)
  set_target_properties(test_plugin_device_only PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_executable(test_library_host
      "${CMAKE_CURRENT_SOURCE_DIR}/common/fork_unload/helpers/test_library_host.cpp")
  target_link_libraries(test_library_host PRIVATE iov2_test_options ${CMAKE_DL_LIBS})
  target_include_directories(test_library_host PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(test_library_host PRIVATE ${IOV2_TEST_PLUGIN_DEFS})
  set_target_properties(test_library_host PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_dependencies(test_common_fork_unload test_plugin_device_only test_library_host)
  target_compile_definitions(test_common_fork_unload PRIVATE
      IOV2_TEST_LIBRARY_HOST="$<TARGET_FILE:test_library_host>"
      IOV2_TEST_DEVICE_PLUGIN="$<TARGET_FILE:test_plugin_device_only>")
endif()

# A singleton of the user's own, used from the program and from a plugin, both built with
# -fvisibility-inlines-hidden; clang also gets -fvisibility-inlines-hidden-static-local-var,
# which Apple clang implies, so that Linux hides what macOS does. The program exports its
# symbols for the plugin to bind to. Not on Windows, where DLLs share no inline state.
if(NOT WIN32)
  set(IOV2_TEST_HIDE_INLINES
      -fvisibility-inlines-hidden
      $<$<CXX_COMPILER_ID:Clang,AppleClang>:-fvisibility-inlines-hidden-static-local-var>)
  add_library(test_plugin_sing_temp MODULE
      "${CMAKE_CURRENT_SOURCE_DIR}/common/sing_temp_modules/plugins/test_plugin_sing_temp.cpp")
  target_link_libraries(test_plugin_sing_temp PRIVATE iov2_test_subject iov2_test_options)
  target_include_directories(test_plugin_sing_temp PRIVATE
      ${IOV2_TEST_SUBJECT_INCLUDE_DIRS} "${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_definitions(test_plugin_sing_temp PRIVATE ${IOV2_TEST_PLUGIN_DEFS})
  target_compile_options(test_plugin_sing_temp PRIVATE ${IOV2_TEST_HIDE_INLINES})
  set_target_properties(test_plugin_sing_temp PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_dependencies(test_common_sing_temp_modules test_plugin_sing_temp)
  target_compile_options(test_common_sing_temp_modules PRIVATE ${IOV2_TEST_HIDE_INLINES})
  set_target_properties(test_common_sing_temp_modules PROPERTIES ENABLE_EXPORTS ON)
  target_link_options(test_common_sing_temp_modules PRIVATE
      $<$<PLATFORM_ID:Darwin>:LINKER:-export_dynamic>)
  target_link_libraries(test_common_sing_temp_modules PRIVATE ${CMAKE_DL_LIBS})
  target_compile_definitions(test_common_sing_temp_modules PRIVATE
      IOV2_TEST_SING_TEMP_PLUGIN="$<TARGET_FILE:test_plugin_sing_temp>"
      ${IOV2_TEST_PLUGIN_DEFS})
endif()

# A DLL holding only the standard streams, loaded and unloaded by a host of its own, which the
# suite starts with the thread in each locale mode: setting the streams up under the loader
# lock must not wait on a thread. Windows only; the host links no IOv2.
if(WIN32)
  add_library(test_plugin_loader_lock MODULE
      "${CMAKE_CURRENT_SOURCE_DIR}/io/objects/loader_lock/plugins/test_plugin_loader_lock.cpp")
  target_link_libraries(test_plugin_loader_lock PRIVATE iov2_test_subject iov2_test_options)
  target_include_directories(test_plugin_loader_lock PRIVATE
      ${IOV2_TEST_SUBJECT_INCLUDE_DIRS} "${CMAKE_CURRENT_SOURCE_DIR}")
  set_target_properties(test_plugin_loader_lock PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_executable(test_loader_lock_host
      "${CMAKE_CURRENT_SOURCE_DIR}/io/objects/loader_lock/helpers/test_loader_lock_host.cpp")
  target_link_libraries(test_loader_lock_host PRIVATE iov2_test_options)
  target_include_directories(test_loader_lock_host PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  set_target_properties(test_loader_lock_host PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
  add_dependencies(test_io_objects_loader_lock test_plugin_loader_lock test_loader_lock_host)
  target_compile_definitions(test_io_objects_loader_lock PRIVATE
      IOV2_TEST_LOADER_LOCK_PLUGIN="$<TARGET_FILE:test_plugin_loader_lock>"
      IOV2_TEST_LOADER_LOCK_HOST="$<TARGET_FILE:test_loader_lock_host>")
endif()

# The CRT's threadlocale.obj, a Link option: every thread keeps a locale of its own while
# _configthreadlocale(0) reports global mode. Found on the linker's library path, as the CRT's
# own libraries are.
if(WIN32)
  target_link_options(test_common_threadlocale PRIVATE threadlocale.obj)
endif()

# A singleton of the user's own whose constructor, registering the exit hook, is in a shared
# library that keeps its statics to itself: -fvisibility-ms-compat as iov2_export.h advises,
# and on Windows a DLL, which always does. The suite links it as a user's program would.
add_library(test_lib_sing_temp_hook SHARED
    "${CMAKE_CURRENT_SOURCE_DIR}/common/sing_temp_modules/libs/test_lib_sing_temp_hook.cpp")
target_link_libraries(test_lib_sing_temp_hook PRIVATE iov2_test_subject iov2_test_options)
target_include_directories(test_lib_sing_temp_hook PRIVATE
    ${IOV2_TEST_SUBJECT_INCLUDE_DIRS} "${CMAKE_CURRENT_SOURCE_DIR}")
if(NOT MSVC)
  target_compile_options(test_lib_sing_temp_hook PRIVATE -fvisibility-ms-compat)
endif()
set_target_properties(test_lib_sing_temp_hook PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${IOV2_TEST_BIN_DIR}")
target_link_libraries(test_common_sing_temp_modules PRIVATE test_lib_sing_temp_hook)

list(LENGTH IOV2_TEST_ALL_SOURCES IOV2_TEST_SOURCE_TOTAL)
list(LENGTH IOV2_TEST_SUITE_DIRS IOV2_TEST_SUITE_COUNT)
message(STATUS
    "IOv2 tests: ${IOV2_TEST_SOURCE_TOTAL} sources in "
    "${IOV2_TEST_SUITE_COUNT} suites (mode=${IOV2_TEST_MODE}, "
    "consumer=${IOV2_TEST_CONSUMER})")
