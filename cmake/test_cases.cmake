# SPDX-License-Identifier: Apache-2.0
# Read by ctest (tests/CMakeLists.txt puts it into TEST_INCLUDE_FILES): one test per case of anvil_test, named like the
# case, so that `ctest -j 8` runs them side by side and a failure names its case. The list comes from
# `anvil_test --list` at the start of each ctest run, a new case needs no new cmake run.
#
# Cases of one group, the first word of the name, share fixed folders, files or ports and never run at the same time.
# The screen groups (windows, Direct3D, OpenGL, SDL, game pads) form one group, the network groups another. The cases
# of the launcher view draw without a window into folders of their own and run side by side.
#
# Expects ANVIL_TEST_EXE (the program), ANVIL_TEST_DIR (the working directory, as for the whole program).
set(data_dir ".local/game")  # the default of re_test_main: the run without arguments looks there too
if(NOT EXISTS "${ANVIL_TEST_EXE}")
  # Not built (or ctest without -C for a multi-config build): one test that fails and says so.
  add_test(anvil_test_not_built "anvil_test, not built for configuration '${config}'")
  return()
endif()
execute_process(COMMAND "${ANVIL_TEST_EXE}" --list WORKING_DIRECTORY "${ANVIL_TEST_DIR}" OUTPUT_VARIABLE listed
  RESULT_VARIABLE listed_result)
string(REPLACE "\r" "" listed "${listed}")
string(REGEX REPLACE "\n$" "" listed "${listed}")
string(REPLACE "\n" ";" cases "${listed}")
if(NOT listed_result EQUAL 0 OR NOT cases)
  # No case is no green run: the filter "=" selects nothing, the program fails with "kein Testfall lief".
  add_test(anvil_test_no_cases "${ANVIL_TEST_EXE}" "${data_dir}" "=")
  set_tests_properties(anvil_test_no_cases PROPERTIES WORKING_DIRECTORY "${ANVIL_TEST_DIR}")
  return()
endif()
foreach(name IN LISTS cases)
  string(REGEX MATCH "^[a-z0-9]+" group "${name}")
  if(group MATCHES "^(win32|present|gl|sdl|gamepad)$")
    set(group "screen")
  elseif(group MATCHES "^(lobby|match)$")
    set(group "network")
  endif()
  add_test("${name}" "${ANVIL_TEST_EXE}" "${data_dir}" "=${name}")
  set_tests_properties("${name}" PROPERTIES WORKING_DIRECTORY "${ANVIL_TEST_DIR}" LABELS "${group}"
    SKIP_REGULAR_EXPRESSION "bersprungen, braucht")
  if(NOT name MATCHES "^launcher_ui_")
    set_tests_properties("${name}" PROPERTIES RESOURCE_LOCK "${group}")
  endif()
endforeach()
