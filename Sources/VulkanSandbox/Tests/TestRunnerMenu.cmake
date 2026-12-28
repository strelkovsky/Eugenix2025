# Compare the active OpenGL registrations with the Vulkan CLI, including display order.
set(original "${CMAKE_CURRENT_LIST_DIR}/../../OpenGLSandbox/main.cpp")
if(EXISTS "${original}")
    file(STRINGS "${original}" entries REGEX "^REGISTER_TEST\\(")
    set(expected "")
    foreach(entry IN LISTS entries)
        if(entry MATCHES [=[^REGISTER_TEST\("([0-9]+)",[ ]*"([^"]+)"]=])
            set(id "${CMAKE_MATCH_1}")
            set(title "${CMAKE_MATCH_2}")
            if(id LESS_EQUAL 5)
                set(id "gl${id}")
            endif()
            string(APPEND expected "${id} - ${title}\n")
        endif()
    endforeach()
    execute_process(COMMAND "${APP}" --list OUTPUT_VARIABLE listed COMMAND_ERROR_IS_FATAL ANY)
    string(APPEND expected "80 - DebugDraw\n81 - GfxBenchmark - Bistro\n82 - Compute - Cooperative Vector\n83 - Scene Renderer - Sun Court\n84 - Scene Renderer - glTF Viewer\n")
    execute_process(COMMAND "${APP}" --list-all OUTPUT_VARIABLE full COMMAND_ERROR_IS_FATAL ANY)
    set(legacy "1 - Clear\n2 - Triangle\n3 - Dynamic rendering\n4 - UBO\n5 - Texture\n")
    if(NOT full STREQUAL "${legacy}${expected}")
        message(FATAL_ERROR "VulkanSandbox --list-all differs from the browser registry")
    endif()
    if(NOT listed STREQUAL expected)
        message(FATAL_ERROR "VulkanSandbox --list differs from the active tests in ${original}\n${listed}")
    endif()
endif()

# Exercise the interactive loop and resource teardown in a single process.
set(input "${CMAKE_CURRENT_BINARY_DIR}/menu-input.txt")
file(WRITE "${input}" "\n 21 \ninvalid\n\n66\n79\n1\ngl1\n71\n50\n80\n85\nQ\n")
execute_process(COMMAND "${APP}" --console --frames 4 INPUT_FILE "${input}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result TIMEOUT 50)
file(REMOVE "${input}")

string(REGEX MATCHALL "Running (gl)?[0-9]+ -" runs "${output}")
string(REGEX MATCHALL "App exit with code - 0" exits "${output}")
list(LENGTH exits count)
if(NOT result STREQUAL "0" OR NOT count EQUAL 10
    OR NOT runs STREQUAL "Running 21 -;Running 21 -;Running 66 -;Running 79 -;Running 1 -;Running gl1 -;Running 71 -;Running 50 -;Running 80 -;Running 85 -"
    OR NOT output MATCHES "Unknown test"
    OR "${output}${errors}" MATCHES "ERROR VALIDATION|SYNC-HAZARD|VUID-")
    message(FATAL_ERROR "TestRunner menu failed (${result})\n${output}\n${errors}")
endif()
