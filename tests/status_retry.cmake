cmake_minimum_required(VERSION 3.20)

if(CASE STREQUAL "unicode_repo")
    set(repo "${CMAKE_CURRENT_BINARY_DIR}/status-retry 中文 空間")
else()
    set(repo "${CMAKE_CURRENT_BINARY_DIR}/status-${CASE}")
endif()
file(REMOVE_RECURSE "${repo}")
file(MAKE_DIRECTORY "${repo}")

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
set(ENV{TEAM_CODEX_MODEL} "")
set(ENV{TEAM_CLAUDE_MODEL} "")

init_repo("${repo}")

if(CASE STREQUAL "empty")
    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0" OR NOT out MATCHES "No task records yet")
        message(FATAL_ERROR "Expected empty status 0, got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${repo}" --run 20260101T000000-000000000-000)
    if(NOT code STREQUAL "1" OR NOT err MATCHES "not found")
        message(FATAL_ERROR "Expected missing run 1, got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code retry --cwd "${repo}")
    if(NOT code STREQUAL "1" OR NOT err MATCHES "no task records")
        message(FATAL_ERROR "Expected empty retry 1, got ${code}\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "after_success")
    set(ENV{TEAM_TEST_CASE} "success")
    run_team(out err code relay --cwd "${repo}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "0")
        message(FATAL_ERROR "Expected relay 0, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    if(NOT EXISTS "${repo}/.git/team/latest" OR NOT EXISTS "${repo}/.git/team/runs/${run_id}.json")
        message(FATAL_ERROR "Expected persisted run files under .git/team/")
    endif()
    execute_process(COMMAND "${GIT}" -C "${repo}" status --porcelain=v1
                    OUTPUT_VARIABLE git_st RESULT_VARIABLE git_rc)
    if(NOT git_rc STREQUAL "0" OR git_st MATCHES "team")
        message(FATAL_ERROR "Git status polluted by team records: ${git_st}")
    endif()

    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "run_id: ${run_id}"
       OR NOT out MATCHES "status: succeeded"
       OR NOT out MATCHES "stage: done"
       OR NOT out MATCHES "codex_session_id: codex-fixture"
       OR NOT out MATCHES "claude_session_id: claude-fixture"
       OR NOT out MATCHES "retryable: no"
       OR NOT out MATCHES "recent runs:")
        message(FATAL_ERROR "Unexpected summary status (${code}):\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "run_id: ${run_id}"
       OR NOT out MATCHES "Claude Code review:\nChecked \"quotes\"\nUnicode: 測試 😀")
        message(FATAL_ERROR "Unexpected detailed status (${code}):\n${out}\n${err}")
    endif()

    # Retrying a succeeded run must fail without invoking Codex or mutating the record.
    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")
    run_team(out err code retry --cwd "${repo}")
    if(NOT code STREQUAL "1" OR NOT err MATCHES "cannot be retried")
        message(FATAL_ERROR "Expected retry on succeeded run to fail (1), got ${code}\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "retry_review_failure")
    set(ENV{TEAM_TEST_CASE} "review_auth")
    run_team(out err code relay --cwd "${repo}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected relay 126, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "run_id: ${run_id}"
       OR NOT out MATCHES "status: review_failed"
       OR NOT out MATCHES "stage: review"
       OR NOT out MATCHES "codex_session_id: codex-fixture"
       OR NOT out MATCHES "retryable: yes"
       OR NOT out MATCHES "exit_code: 126")
        message(FATAL_ERROR "Unexpected status after review failure (${code}):\n${out}\n${err}")
    endif()

    # Codex must NEVER be invoked during retry. Point TEAM_CODEX to a non-existent path.
    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")

    # First retry fails again -> remains review_failed, retry_count=1, codex_session_id preserved.
    run_team(out err code retry --cwd "${repo}" --timeout-ms 5000)
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected first retry 126, got ${code}\n${out}\n${err}")
    endif()
    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "status: review_failed"
       OR NOT out MATCHES "retry_count: 1"
       OR NOT out MATCHES "codex_session_id: codex-fixture"
       OR NOT out MATCHES "retryable: yes")
        message(FATAL_ERROR "Unexpected status after failed retry (${code}):\n${out}\n${err}")
    endif()

    # Second retry succeeds -> succeeded, done, retry_count=2, new claude_session_id & review.
    set(ENV{TEAM_TEST_CASE} "retry_success")
    run_team(out err code retry --cwd "${repo}" --run "${run_id}" --timeout-ms 5000)
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "Claude Code conversation: claude-retry"
       OR NOT out MATCHES "Claude Code review:\nRetry review passed\nUnicode: 重試成功")
        message(FATAL_ERROR "Expected retry success (0), got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "status: succeeded"
       OR NOT out MATCHES "stage: done"
       OR NOT out MATCHES "retry_count: 2"
       OR NOT out MATCHES "exit_code: 0"
       OR NOT out MATCHES "codex_session_id: codex-fixture"
       OR NOT out MATCHES "claude_session_id: claude-retry"
       OR NOT out MATCHES "retryable: no"
       OR NOT out MATCHES "Retry review passed")
        message(FATAL_ERROR "Unexpected status after retry success (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "retry_rejects")
    # 1) edit_failed cannot be retried
    set(ENV{TEAM_TEST_CASE} "auth")
    run_team(out err code relay --cwd "${repo}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected edit auth 126, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" edit_run_id)
    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")
    run_team(out err code retry --cwd "${repo}" --run "${edit_run_id}")
    if(NOT code STREQUAL "1" OR NOT err MATCHES "cannot be retried")
        message(FATAL_ERROR "Expected edit_failed retry rejection (1), got ${code}\n${out}\n${err}")
    endif()

    # 2) non-existent run ID rejected
    run_team(out err code retry --cwd "${repo}" --run 20260101T000000-000000000-999)
    if(NOT code STREQUAL "1" OR NOT err MATCHES "not found")
        message(FATAL_ERROR "Expected unknown run retry rejection (1), got ${code}\n${out}\n${err}")
    endif()

    # 3) HEAD changed after review_failed -> retry must reject
    set(ENV{TEAM_CODEX} "${MOCK}")
    set(ENV{TEAM_TEST_CASE} "review_auth")
    run_team(out err code relay --cwd "${repo}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected review_auth 126, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" review_run_id)

    git_in("${repo}" add -- "selected data.txt")
    git_in("${repo}" -c "user.name=Relay Fixture" -c "user.email=fixture@example.invalid"
           -c commit.gpgsign=false -c core.hooksPath=.git/no-fixture-hooks
           commit --quiet -m moved-head)
    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")
    set(ENV{TEAM_TEST_CASE} "retry_success")
    run_team(out err code retry --cwd "${repo}" --run "${review_run_id}")
    if(NOT code STREQUAL "1" OR NOT err MATCHES "HEAD differs")
        message(FATAL_ERROR "Expected HEAD mismatch rejection (1), got ${code}\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "unicode_repo")
    set(ENV{TEAM_TEST_CASE} "review_auth")
    run_team(out err code relay --cwd "${repo}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected unicode relay 126, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0" OR NOT out MATCHES "status: review_failed")
        message(FATAL_ERROR "Unexpected unicode status (${code}):\n${out}\n${err}")
    endif()

    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")
    set(ENV{TEAM_TEST_CASE} "retry_success")
    run_team(out err code retry --cwd "${repo}" --timeout-ms 5000)
    if(NOT code STREQUAL "0" OR NOT out MATCHES "Unicode: 重試成功")
        message(FATAL_ERROR "Expected unicode retry 0, got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0" OR NOT out MATCHES "status: succeeded" OR NOT out MATCHES "retry_count: 1")
        message(FATAL_ERROR "Unexpected unicode detailed status (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "worktree")
    set(wt "${CMAKE_CURRENT_BINARY_DIR}/status-wt 工作區")
    file(REMOVE_RECURSE "${wt}")
    git_in("${repo}" worktree add --quiet -b wt-branch "${wt}")

    set(ENV{TEAM_TEST_CASE} "review_auth")
    run_team(out err code relay --cwd "${wt}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected worktree relay 126, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    set(ENV{TEAM_CODEX} "${wt}/codex-must-not-run")
    set(ENV{TEAM_TEST_CASE} "retry_success")
    run_team(out err code retry --cwd "${wt}" --timeout-ms 5000)
    if(NOT code STREQUAL "0" OR NOT out MATCHES "Retry review passed")
        message(FATAL_ERROR "Expected worktree retry 0, got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${wt}" --run "${run_id}")
    if(NOT code STREQUAL "0" OR NOT out MATCHES "status: succeeded" OR NOT out MATCHES "retry_count: 1")
        message(FATAL_ERROR "Unexpected worktree status (${code}):\n${out}\n${err}")
    endif()

    # Main repo must have no task records from the worktree.
    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0" OR NOT out MATCHES "No task records yet")
        message(FATAL_ERROR "Worktree records leaked into main repo:\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "retry_review_cancel")
    set(ENV{TEAM_TEST_CASE} "review_interrupt")
    run_team(out err code relay --cwd "${repo}" --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "130")
        message(FATAL_ERROR "Expected review interrupt 130, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "status: canceled"
       OR NOT out MATCHES "stage: review"
       OR NOT out MATCHES "retryable: yes")
        message(FATAL_ERROR "Unexpected status after review cancel (${code}):\n${out}\n${err}")
    endif()

    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")
    set(ENV{TEAM_TEST_CASE} "retry_success")
    run_team(out err code retry --cwd "${repo}" --timeout-ms 5000)
    if(NOT code STREQUAL "0" OR NOT out MATCHES "Retry review passed")
        message(FATAL_ERROR "Expected retry after cancel 0, got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0" OR NOT out MATCHES "status: succeeded" OR NOT out MATCHES "retry_count: 1")
        message(FATAL_ERROR "Unexpected status after cancel retry (${code}):\n${out}\n${err}")
    endif()

else()
    message(FATAL_ERROR "Unknown status_retry test case: ${CASE}")
endif()
