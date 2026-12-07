cmake_minimum_required(VERSION 3.20)

set(work "${CMAKE_CURRENT_BINARY_DIR}/process ${CASE} 測試")
file(MAKE_DIRECTORY "${work}")
file(REMOVE "${work}/output-seen.txt" "${work}/descendant-started.txt"
            "${work}/descendant-survived.txt")
file(WRITE "${work}/working-directory.txt" "fixture\n")
file(COPY "${MOCK}" DESTINATION "${work}")
get_filename_component(mock_name "${MOCK}" NAME)
set(agent "${work}/${mock_name}")
set(run "${TEAM}" run --cwd "${work}")

if(CASE STREQUAL "stream")
    execute_process(
        COMMAND ${run} --timeout-ms 5000 -- "${agent}" stream [=[arg "quoted"\]=] ""
        COMMAND "${agent}" observe
        WORKING_DIRECTORY "${work}"
        RESULTS_VARIABLE results ERROR_VARIABLE error TIMEOUT 10
    )
    if(NOT results STREQUAL "0;0" OR NOT error MATCHES "mock diagnostic")
        message(FATAL_ERROR "Streaming handshake failed: ${results} ${error}")
    endif()
elseif(CASE STREQUAL "cancel")
    execute_process(COMMAND ${run} --timeout-ms 800 -- "${agent}" tree
                    RESULT_VARIABLE result ERROR_VARIABLE error TIMEOUT 5)
    if(NOT result STREQUAL "124" OR NOT EXISTS "${work}/descendant-started.txt")
        message(FATAL_ERROR "The descendant did not start before cancellation: ${result} ${error}")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 2.4)
    if(EXISTS "${work}/descendant-survived.txt")
        message(FATAL_ERROR "The descendant survived cancellation")
    endif()
else()
    if(CASE STREQUAL "exit")
        set(command "${agent}" exit)
        set(expected 7)
    elseif(CASE STREQUAL "timeout")
        set(command "${agent}" wait)
        set(expected 124)
    elseif(CASE STREQUAL "missing")
        set(command "${work}/does-not-exist")
        set(expected 125)
    else()
        message(FATAL_ERROR "Unknown test case: ${CASE}")
    endif()
    execute_process(COMMAND ${run} --timeout-ms 250 -- ${command}
                    RESULT_VARIABLE result ERROR_VARIABLE error TIMEOUT 5)
    if(NOT result STREQUAL expected)
        message(FATAL_ERROR "Expected status ${expected}, got ${result}: ${error}")
    endif()
endif()
