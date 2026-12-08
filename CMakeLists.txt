cmake_minimum_required(VERSION 3.20)
project(terminal_ai_team VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(team src/main.c src/runner.c src/relay.c src/agent.c src/json.c src/review_output.c
    src/buffer.c src/run_store.c src/ui.c src/ui_view.c src/ui_terminal.c)

if(WIN32)
    target_sources(team PRIVATE src/process_windows.c src/run_files_windows.c)
    target_compile_definitions(team PRIVATE _WIN32_WINNT=0x0601)
    if(MINGW)
        target_link_options(team PRIVATE -municode)
    endif()
else()
    target_sources(team PRIVATE src/process_posix.c src/run_files_posix.c)
    target_compile_definitions(team PRIVATE _POSIX_C_SOURCE=200809L)
    if(APPLE)
        target_compile_definitions(team PRIVATE _DARWIN_C_SOURCE)
    endif()
endif()

function(enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

enable_warnings(team)
install(TARGETS team RUNTIME DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_executable(review_output_test tests/review_output.c src/review_output.c)
    target_include_directories(review_output_test PRIVATE src)
    enable_warnings(review_output_test)
    if(NOT WIN32)
        target_compile_definitions(review_output_test PRIVATE _POSIX_C_SOURCE=200809L)
    endif()
    add_test(NAME review_output COMMAND review_output_test "${CMAKE_CURRENT_BINARY_DIR}/review-output.test")
    find_package(Git REQUIRED)
    add_executable(mock_agent tests/mock_agent.c)
    add_executable(mock_relay tests/mock_relay.c)
    enable_warnings(mock_agent)
    enable_warnings(mock_relay)
    if(NOT WIN32)
        target_compile_definitions(mock_agent PRIVATE _POSIX_C_SOURCE=200809L)
        target_compile_definitions(mock_relay PRIVATE _POSIX_C_SOURCE=200809L)
    endif()
    foreach(case stream cancel exit timeout missing)
        add_test(NAME process_${case} COMMAND "${CMAKE_COMMAND}"
            "-DTEAM=$<TARGET_FILE:team>" "-DMOCK=$<TARGET_FILE:mock_agent>"
            "-DCASE=${case}" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/process.cmake")
        set_tests_properties(process_${case} PROPERTIES TIMEOUT 15)
    endforeach()
    set(relay_cases success auth quota timeout missing no_diff no_terminal_event unsafe review_auth)
    list(APPEND relay_cases codex_unicode_override claude_unicode_override)
    if(NOT WIN32)
        list(APPEND relay_cases interrupt)
    endif()
    foreach(case IN LISTS relay_cases)
        add_test(NAME relay_${case} COMMAND "${CMAKE_COMMAND}"
            "-DTEAM=$<TARGET_FILE:team>" "-DMOCK=$<TARGET_FILE:mock_relay>"
            "-DGIT=${GIT_EXECUTABLE}" "-DCASE=${case}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/relay.cmake")
        set_tests_properties(relay_${case} PROPERTIES TIMEOUT 20)
    endforeach()
    set(status_cases empty after_success retry_review_failure retry_rejects unicode_repo worktree)
    if(NOT WIN32)
        list(APPEND status_cases retry_review_cancel)
    endif()
    foreach(case IN LISTS status_cases)
        add_test(NAME status_${case} COMMAND "${CMAKE_COMMAND}"
            "-DTEAM=$<TARGET_FILE:team>" "-DMOCK=$<TARGET_FILE:mock_relay>"
            "-DGIT=${GIT_EXECUTABLE}" "-DCASE=${case}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/status_retry.cmake")
        set_tests_properties(status_${case} PROPERTIES TIMEOUT 25)
    endforeach()
    set(multi_cases agy_opencode opencode_claude claude_codex retry_switch_reviewer
                    invalid_agent_and_legacy agy_opencode_unicode)
    foreach(case IN LISTS multi_cases)
        add_test(NAME multi_${case} COMMAND "${CMAKE_COMMAND}"
            "-DTEAM=$<TARGET_FILE:team>" "-DMOCK=$<TARGET_FILE:mock_relay>"
            "-DGIT=${GIT_EXECUTABLE}" "-DCASE=${case}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/multi_cli.cmake")
        set_tests_properties(multi_${case} PROPERTIES TIMEOUT 25)
    endforeach()
    foreach(case handoff_pass handoff_limit invalid_handoff followup send_reject retry_handoff)
        add_test(NAME rounds_${case} COMMAND "${CMAKE_COMMAND}"
            "-DTEAM=$<TARGET_FILE:team>" "-DMOCK=$<TARGET_FILE:mock_relay>"
            "-DGIT=${GIT_EXECUTABLE}" "-DCASE=${case}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/handoff_send.cmake")
        set_tests_properties(rounds_${case} PROPERTIES TIMEOUT 30)
    endforeach()
    foreach(case empty invalid timeline selection unicode)
        add_test(NAME ui_${case} COMMAND "${CMAKE_COMMAND}"
            "-DTEAM=$<TARGET_FILE:team>" "-DMOCK=$<TARGET_FILE:mock_relay>"
            "-DGIT=${GIT_EXECUTABLE}" "-DCASE=${case}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/ui.cmake")
        set_tests_properties(ui_${case} PROPERTIES TIMEOUT 30)
    endforeach()
endif()
