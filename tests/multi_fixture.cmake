function(git_in dir)
    execute_process(COMMAND "${GIT}" -C "${dir}" ${ARGN}
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "Git failed (${result}) in ${dir}: ${out} ${err}")
    endif()
endfunction()

function(init_repo dir)
    git_in("${dir}" init --quiet)
    file(WRITE "${dir}/selected data.txt" "original\n")
    file(WRITE "${dir}/private.txt" "private original\n")
    git_in("${dir}" add -- "selected data.txt" private.txt)
    git_in("${dir}" -c "user.name=Relay Fixture" -c "user.email=fixture@example.invalid"
           -c commit.gpgsign=false -c core.hooksPath=.git/no-fixture-hooks
           commit --allow-empty --quiet -m fixture)
endfunction()

function(run_team out_var err_var code_var)
    execute_process(
        COMMAND "${TEAM}" ${ARGN}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error
        TIMEOUT 15 ENCODING UTF-8
    )
    set(${out_var} "${output}" PARENT_SCOPE)
    set(${err_var} "${error}" PARENT_SCOPE)
    set(${code_var} "${result}" PARENT_SCOPE)
endfunction()

function(extract_run_id stderr_text out_var)
    if(stderr_text MATCHES "team: run ([0-9]+T[0-9]+-[0-9]+-[0-9]+)")
        set(${out_var} "${CMAKE_MATCH_1}" PARENT_SCOPE)
    else()
        message(FATAL_ERROR "Could not extract run_id from stderr:\n${stderr_text}")
    endif()
endfunction()

set(ENV{TEAM_CODEX} "${MOCK}")
set(ENV{TEAM_CLAUDE} "${MOCK}")
set(ENV{TEAM_AGY} "${MOCK}")
set(ENV{TEAM_OPENCODE} "${MOCK}")
set(ENV{TEAM_CODEX_MODEL} "")
set(ENV{TEAM_CLAUDE_MODEL} "")
set(ENV{TEAM_AGY_MODEL} "")
set(ENV{TEAM_OPENCODE_MODEL} "")
set(ENV{TEAM_TEST_CASE} "${CASE}")
