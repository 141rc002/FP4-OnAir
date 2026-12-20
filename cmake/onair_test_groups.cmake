# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Kristijonas Adomaitis and OnAir contributors
#
# Test groups: the ~800 small test programs are linked into ~40 programs of up to 25 tests each. Each test file is still compiled on its
# own (as an OBJECT library under its old target name, with its main renamed), but there are 40 links instead of 800. Every ctest name,
# argument list, label and timeout stays the same: a test runs as "<group program> <test target> <its own arguments>", and the group's main
# hands the test argv[0] = the group program and its own arguments. -DONAIR_TEST_GROUPS=OFF builds one program per test as before.
#
# Left out (plain programs): the names in ONAIR_TG_STANDALONE (they run themselves again through argv[0], look for their own file, or
# define the same global function as another test), KAAL/KAVA tests, targets outside the root folder, and files whose main is not a plain
# int main() / int main(int, char**).

option(ONAIR_TEST_GROUPS "Link the small test programs into a few shared programs (one link per 25 tests)" ON)

set(ONAIR_TG_STANDALONE
  test_qa_sweep test_common_threads test_custom_bandwidth_all test_spectran_missing test_winradio test_sens41tv test_debug_dump
  test_session_crash test_api_policy test_hfdig_codec2bundle
  test_sens39c test_sens40b test_sens40b3   # each defines its own global calibrate() / points()
)
set(ONAIR_TG_MAX 25)
# a renamed main has no implicit "return 0": a test that falls off its end must fail to compile, not return garbage
set(ONAIR_TG_RETURN_OPT "$<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang,AppleClang>:-Werror=return-type>")

# main's line in a test file: "argv", "none" (int main()), or "" (no main, several, or another signature)
function(_onair_tg_main_kind _file _out)
  set(_kind "")
  if(EXISTS "${_file}")
    file(STRINGS "${_file}" _mains REGEX "^[ \t]*int[ \t]+main[ \t]*\\(")
    list(LENGTH _mains _n)
    if(_n EQUAL 1)
      if(_mains MATCHES "main[ \t]*\\([ \t]*(void)?[ \t]*\\)[ \t]*\\{")
        set(_kind none)
      elseif(_mains MATCHES "main[ \t]*\\([ \t]*int[ \t]*[A-Za-z_0-9]*[ \t]*,[ \t]*char[ \t]*\\*[ \t]*(\\*[ \t]*[A-Za-z_0-9]*|[A-Za-z_0-9]+[ \t]*\\[[ \t]*\\])[ \t]*\\)[ \t]*\\{")
        set(_kind argv)
      endif()
    endif()
  endif()
  set(${_out} "${_kind}" PARENT_SCOPE)
endfunction()

function(add_executable _name)
  set(_group FALSE)
  if(ONAIR_TEST_GROUPS AND DECT2_BUILD_TESTS AND _name MATCHES "^test_" AND NOT _name MATCHES "kaal|kava|KAAL|KAVA"
     AND "${CMAKE_CURRENT_SOURCE_DIR}" STREQUAL "${ONAIR_ROOT}" AND NOT _name IN_LIST ONAIR_TG_STANDALONE AND ARGC GREATER 1)
    set(_srcs ${ARGN})
    set(_group TRUE)
    set(_kind "")
    foreach(_s IN LISTS _srcs)
      if(_s MATCHES "^(WIN32|MACOSX_BUNDLE|EXCLUDE_FROM_ALL|IMPORTED|ALIAS)$" OR _s MATCHES "\\$<")
        set(_group FALSE)
        break()
      endif()
      if(NOT IS_ABSOLUTE "${_s}")
        set(_s "${CMAKE_CURRENT_SOURCE_DIR}/${_s}")
      endif()
      if(_s MATCHES "\\.(cpp|cc|cxx|mm|c)$")
        _onair_tg_main_kind("${_s}" _k)
        if(_k)
          if(_kind)   # two files with a main
            set(_group FALSE)
            break()
          endif()
          set(_kind ${_k})
          set(_main_src "${_s}")
        endif()
      endif()
    endforeach()
    if(NOT _kind OR NOT _main_src MATCHES "/tests/")
      set(_group FALSE)
    endif()
  endif()
  if(NOT _group)
    _add_executable(${ARGV})
    return()
  endif()
  add_library(${_name} OBJECT ${ARGN})
  target_compile_definitions(${_name} PRIVATE main=onair_tg_${_name}_main)
  target_compile_options(${_name} PRIVATE "${ONAIR_TG_RETURN_OPT}")
  file(RELATIVE_PATH _rel "${ONAIR_ROOT}/tests" "${_main_src}")
  get_filename_component(_folder "${_rel}" DIRECTORY)
  if(NOT _folder)
    set(_folder root)
  endif()
  string(REGEX REPLACE "/.*" "" _folder "${_folder}")
  set_target_properties(${_name} PROPERTIES ONAIR_TG_KEY "${_folder}" ONAIR_TG_MAIN "${_kind}")
  set_property(GLOBAL APPEND PROPERTY ONAIR_TG_MEMBERS ${_name})
endfunction()

# add_test(NAME n COMMAND <grouped test> args...) -> add_test(NAME n COMMAND <its group program> <grouped test> args...). Each argument is
# passed on in a bracket argument, so empty ones and ones with ";" reach the test exactly as written.
function(add_test)
  set(_code "_add_test(")
  set(_after_command FALSE)
  set(_named FALSE)
  if(ARGC GREATER 0 AND "${ARGV0}" STREQUAL "NAME")
    set(_named TRUE)
  endif()
  math(EXPR _last "${ARGC} - 1")
  foreach(_i RANGE 0 ${_last})
    set(_a "${ARGV${_i}}")
    if(_after_command)
      set(_after_command FALSE)
      if(TARGET "${_a}")
        get_target_property(_key "${_a}" ONAIR_TG_KEY)
        if(_key)
          string(APPEND _code " [==[$<TARGET_PROPERTY:${_a},ONAIR_TG_EXE>]==]")
        endif()
      endif()
    elseif(_named AND _a STREQUAL "COMMAND")
      set(_after_command TRUE)
    endif()
    string(APPEND _code " [==[${_a}]==]")
  endforeach()
  string(APPEND _code ")")
  cmake_language(EVAL CODE "${_code}")
endfunction()

# At the end of the root folder: pack the tests into groups (in folder order, up to ONAIR_TG_MAX each; two tests that compile the same
# non-test source file go to different groups, or its symbols would be there twice), write each group's main and link it.
function(onair_tg_finish)
  get_property(_members GLOBAL PROPERTY ONAIR_TG_MEMBERS)
  if(NOT _members)
    return()
  endif()
  set(_keyed "")
  foreach(_m IN LISTS _members)
    get_target_property(_key ${_m} ONAIR_TG_KEY)
    list(APPEND _keyed "${_key}|${_m}")
  endforeach()
  list(SORT _keyed)
  set(_ngroups 0)
  set(_open "")   # the groups with room, oldest first
  set(_all_groups "")
  foreach(_km IN LISTS _keyed)
    string(REGEX REPLACE "^[^|]*\\|" "" _m "${_km}")
    string(REGEX REPLACE "\\|.*" "" _key "${_km}")
    # the member's own non-test sources (the files it compiles that another test may compile too)
    get_target_property(_srcs ${_m} SOURCES)
    set(_shared "")
    foreach(_s IN LISTS _srcs)
      if(NOT _s MATCHES "(^|/)tests/" AND _s MATCHES "\\.(cpp|cc|cxx|c|mm)$")
        get_filename_component(_abs "${_s}" ABSOLUTE BASE_DIR "${ONAIR_ROOT}")
        list(APPEND _shared "${_abs}")
      endif()
    endforeach()
    set(_g "")
    set(_try ${_open})   # the newest group first (keeps a folder together), then any older one with room
    if(_try)
      list(GET _try -1 _newest)
      list(REMOVE_ITEM _try ${_newest})
      list(INSERT _try 0 ${_newest})
    endif()
    foreach(_c IN LISTS _try)
      get_property(_cm GLOBAL PROPERTY ONAIR_TG_${_c}_MEMBERS)
      get_property(_cs GLOBAL PROPERTY ONAIR_TG_${_c}_SHARED)
      list(LENGTH _cm _cn)
      if(_cn GREATER_EQUAL ONAIR_TG_MAX)
        continue()
      endif()
      set(_clash FALSE)
      foreach(_s IN LISTS _shared)
        if(_s IN_LIST _cs)
          set(_clash TRUE)
          break()
        endif()
      endforeach()
      if(NOT _clash)
        set(_g ${_c})
        break()
      endif()
    endforeach()
    if(NOT _g)
      math(EXPR _ngroups "${_ngroups} + 1")
      set(_g "tg_${_key}_${_ngroups}")
      list(APPEND _open ${_g})
    endif()
    set_property(GLOBAL APPEND PROPERTY ONAIR_TG_${_g}_MEMBERS ${_m})
    set_property(GLOBAL APPEND PROPERTY ONAIR_TG_${_g}_SHARED ${_shared})
    # a full group takes no more tests
    get_property(_cm GLOBAL PROPERTY ONAIR_TG_${_g}_MEMBERS)
    list(LENGTH _cm _cn)
    if(_cn GREATER_EQUAL ONAIR_TG_MAX)
      list(REMOVE_ITEM _open ${_g})
    endif()
    list(APPEND _all_groups ${_g})
  endforeach()
  list(REMOVE_DUPLICATES _all_groups)

  foreach(_g IN LISTS _all_groups)
    get_property(_gm GLOBAL PROPERTY ONAIR_TG_${_g}_MEMBERS)
    set(_decl "")
    set(_table "")
    set(_objs "")
    set(_libs "")
    set(_deps "")
    set(_lopts "")
    foreach(_m IN LISTS _gm)
      get_target_property(_kind ${_m} ONAIR_TG_MAIN)
      if(_kind STREQUAL "none")
        string(APPEND _decl "int onair_tg_${_m}_main();\nstatic int onair_tg_${_m}_call(int, char**) { return onair_tg_${_m}_main(); }\n")
      else()
        string(APPEND _decl "int onair_tg_${_m}_main(int, char**);\nstatic int onair_tg_${_m}_call(int argc, char** argv) { return onair_tg_${_m}_main(argc, argv); }\n")
      endif()
      string(APPEND _table "    {\"${_m}\", onair_tg_${_m}_call},\n")
      list(APPEND _objs "$<TARGET_OBJECTS:${_m}>")
      get_target_property(_l ${_m} LINK_LIBRARIES)
      if(_l)
        list(APPEND _libs ${_l})
      endif()
      get_target_property(_o ${_m} LINK_OPTIONS)
      if(_o)
        list(APPEND _lopts ${_o})
      endif()
      get_target_property(_d ${_m} MANUALLY_ADDED_DEPENDENCIES)
      if(_d)
        list(APPEND _deps ${_d})
      endif()
      set_target_properties(${_m} PROPERTIES ONAIR_TG_EXE "$<TARGET_FILE:${_g}>" ONAIR_TG_GROUP ${_g})
    endforeach()
    set(_src "${CMAKE_BINARY_DIR}/tg/${_g}_main.cpp")
    file(CONFIGURE OUTPUT "${_src}" CONTENT "// Generated by cmake/onair_test_groups.cmake: the main of a program that holds several tests.
// \"${_g} <test> [args]\" runs <test> with argv[0] = this program and its own arguments.
#include <cstdio>
#include <cstring>

${_decl}
struct OnairTgEntry { const char* name; int (*run)(int, char**); };
static const OnairTgEntry kOnairTgTests[] = {
${_table}};

int main(int argc, char** argv) {
    if (argc >= 2) {
        for (const OnairTgEntry& e : kOnairTgTests) {
            if (std::strcmp(argv[1], e.name) == 0) {
                argv[1] = argv[0];
                return e.run(argc - 1, argv + 1);
            }
        }
    }
    std::fprintf(stderr, \"usage: %s <test> [args]; the tests in this program:\\n\", argc > 0 ? argv[0] : \"${_g}\");
    for (const OnairTgEntry& e : kOnairTgTests) std::fprintf(stderr, \"  %s\\n\", e.name);
    return 2;
}
" @ONLY)
    _add_executable(${_g} "${_src}" ${_objs})
    list(REMOVE_DUPLICATES _libs)
    if(_libs)
      target_link_libraries(${_g} PRIVATE ${_libs})
    endif()
    if(_lopts)
      list(REMOVE_DUPLICATES _lopts)
      target_link_options(${_g} PRIVATE ${_lopts})
    endif()
    if(_deps)
      list(REMOVE_DUPLICATES _deps)
      add_dependencies(${_g} ${_deps})
    endif()
    foreach(_m IN LISTS _gm)
      get_target_property(_nd ${_m} ONAIR_TG_NEEDS_DIAG)
      if(_nd AND NOT "dect2core" IN_LIST _libs)
        target_sources(${_g} PRIVATE ${ONAIR_ROOT}/core/src/common/diag.cpp)
        break()
      endif()
    endforeach()
    if(WIN32)   # the 1 ms timer of every test program (see the WIN32 block of CMakeLists.txt)
      target_sources(${_g} PRIVATE ${ONAIR_ROOT}/tests/common/win_timer.cpp)
      target_link_libraries(${_g} PRIVATE winmm)
    endif()
    if(MINGW AND DEFINED ONAIR_HAVE_TIME64 AND NOT ONAIR_HAVE_TIME64)
      target_sources(${_g} PRIVATE ${ONAIR_ROOT}/core/src/platform/mingw_time64.c)
    endif()
  endforeach()
  list(LENGTH _members _nm)
  list(LENGTH _all_groups _ng)
  message(STATUS "Test groups: ${_nm} tests in ${_ng} programs (-DONAIR_TEST_GROUPS=OFF: one program each)")
endfunction()

cmake_language(DEFER DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" CALL onair_tg_finish)
