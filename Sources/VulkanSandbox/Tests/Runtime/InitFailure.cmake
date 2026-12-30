# Fail before window creation and again after the device exists. The console
# must be able to construct and destroy another application in the same process.
cmake_minimum_required(VERSION 3.24)

function(check_failure variable message_text)
    set(input "${CMAKE_CURRENT_BINARY_DIR}/runtime-failure-input.txt")
    file(WRITE "${input}" "3\n83\nq\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
        EUGENIX_VK_DEVICE_FAULT=off EUGENIX_VK_HOT_RELOAD=off --unset=EUGENIX_BISTRO_HOT_RELOAD
        "${variable}=invalid" "${APP}" --console --frames 2
        INPUT_FILE "${input}" OUTPUT_VARIABLE output ERROR_VARIABLE errors
        RESULT_VARIABLE code TIMEOUT 30)
    file(REMOVE "${input}")

    set(log "${output}${errors}")
    string(REGEX MATCHALL "Running [0-9]+ -" runs "${output}")
    string(REGEX MATCHALL "App exit with code - 1" exits "${output}")
    string(REGEX MATCHALL "${message_text}" diagnostics "${log}")
    list(LENGTH exits exit_count)
    list(LENGTH diagnostics diagnostic_count)
    if(NOT code STREQUAL "0" OR NOT runs STREQUAL "Running 3 -;Running 83 -"
        OR NOT exit_count EQUAL 2 OR NOT diagnostic_count EQUAL 2
        OR log MATCHES "ERROR VALIDATION|SYNC-HAZARD|VUID-")
        message(FATAL_ERROR "Unexpected ${variable} failure handling (${code})\n${log}")
    endif()
endfunction()

check_failure(EUGENIX_VK_DEVICE_FAULT "EUGENIX_VK_DEVICE_FAULT must be off, on or checkpoints")
check_failure(EUGENIX_VK_HOT_RELOAD "Shader hot reload must be on or off")
