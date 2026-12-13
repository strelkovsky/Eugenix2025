# Exercise the interactive loop and resource teardown in a single process.
set(input "${CMAKE_CURRENT_BINARY_DIR}/menu-input.txt")
file(WRITE "${input}" "\n 21 \ninvalid\n\n66\n79\nQ\n")
execute_process(COMMAND "${APP}" --frames 4 INPUT_FILE "${input}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result TIMEOUT 50)
file(REMOVE "${input}")

string(REGEX MATCHALL "Running [0-9]+ -" runs "${output}")
string(REGEX MATCHALL "App exit with code - 0" exits "${output}")
list(LENGTH exits count)
if(NOT result STREQUAL "0" OR NOT count EQUAL 4
    OR NOT runs STREQUAL "Running 21 -;Running 21 -;Running 66 -;Running 79 -"
    OR NOT output MATCHES "Unknown test"
    OR "${output}${errors}" MATCHES "ERROR VALIDATION|SYNC-HAZARD|VUID-")
    message(FATAL_ERROR "TestRunner menu failed (${result})\n${output}\n${errors}")
endif()
