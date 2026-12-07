cmake_minimum_required(VERSION 3.20)

set(repo "${CMAKE_CURRENT_BINARY_DIR}/multi-${CASE}")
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
set(ENV{TEAM_AGY} "${MOCK}")
set(ENV{TEAM_OPENCODE} "${MOCK}")
set(ENV{TEAM_CODEX_MODEL} "")
set(ENV{TEAM_CLAUDE_MODEL} "")
set(ENV{TEAM_AGY_MODEL} "")
set(ENV{TEAM_OPENCODE_MODEL} "")
set(ENV{TEAM_TEST_CASE} "${CASE}")

init_repo("${repo}")

if(CASE STREQUAL "agy_opencode")
    run_team(out err code relay --cwd "${repo}" --editor agy --reviewer opencode --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "agy conversation: agy-edit-1"
       OR NOT out MATCHES "OpenCode conversation: ses_oc_rev_1"
       OR NOT out MATCHES "OpenCode review:\nOpenCode review: no issues found\nUnicode: 審查完成")
        message(FATAL_ERROR "Expected agy->opencode success (0), got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "editor: agy"
       OR NOT out MATCHES "reviewer: opencode"
       OR NOT out MATCHES "editor_session_id: agy-edit-1"
       OR NOT out MATCHES "reviewer_session_id: ses_oc_rev_1"
       OR NOT out MATCHES "status: succeeded"
       OR NOT out MATCHES "OpenCode review:\nOpenCode review: no issues found")
        message(FATAL_ERROR "Unexpected status for agy->opencode (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "opencode_claude")
    run_team(out err code relay --cwd "${repo}" --editor opencode --reviewer claude --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "OpenCode conversation: ses_oc_edit_1"
       OR NOT out MATCHES "Claude Code conversation: claude-fixture"
       OR NOT out MATCHES "Claude Code review:\nChecked \"quotes\"")
        message(FATAL_ERROR "Expected opencode->claude success (0), got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    run_team(out err code status --cwd "${repo}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "editor: opencode"
       OR NOT out MATCHES "reviewer: claude"
       OR NOT out MATCHES "editor_session_id: ses_oc_edit_1"
       OR NOT out MATCHES "reviewer_session_id: claude-fixture")
        message(FATAL_ERROR "Unexpected status for opencode->claude (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "claude_codex")
    run_team(out err code relay --cwd "${repo}" --editor claude --reviewer codex --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "Claude Code conversation: claude-edit-1"
       OR NOT out MATCHES "Codex conversation: codex-review-1"
       OR NOT out MATCHES "Codex review:\nCodex review: LGTM\nUnicode: 審查通過")
        message(FATAL_ERROR "Expected claude->codex success (0), got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "editor: claude"
       OR NOT out MATCHES "reviewer: codex"
       OR NOT out MATCHES "editor_session_id: claude-edit-1"
       OR NOT out MATCHES "reviewer_session_id: codex-review-1")
        message(FATAL_ERROR "Unexpected status for claude->codex (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "retry_switch_reviewer")
    set(ENV{TEAM_TEST_CASE} "review_auth")
    run_team(out err code relay --cwd "${repo}" --editor codex --reviewer claude --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "126")
        message(FATAL_ERROR "Expected initial review_auth 126, got ${code}\n${out}\n${err}")
    endif()
    extract_run_id("${err}" run_id)

    # Ensure neither Codex nor Claude can be called during retry --reviewer opencode.
    set(ENV{TEAM_CODEX} "${repo}/codex-must-not-run")
    set(ENV{TEAM_CLAUDE} "${repo}/claude-must-not-run")
    set(ENV{TEAM_TEST_CASE} "retry_switch_reviewer")
    run_team(out err code retry --cwd "${repo}" --reviewer opencode --timeout-ms 5000)
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "OpenCode conversation: ses_oc_rev_1"
       OR NOT out MATCHES "OpenCode review:\nOpenCode review: no issues found")
        message(FATAL_ERROR "Expected retry --reviewer opencode success (0), got ${code}\n${out}\n${err}")
    endif()

    run_team(out err code status --cwd "${repo}" --run "${run_id}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "editor: codex"
       OR NOT out MATCHES "reviewer: opencode"
       OR NOT out MATCHES "editor_session_id: codex-fixture"
       OR NOT out MATCHES "reviewer_session_id: ses_oc_rev_1"
       OR NOT out MATCHES "retry_count: 1"
       OR NOT out MATCHES "status: succeeded")
        message(FATAL_ERROR "Unexpected status after reviewer switch (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "invalid_agent_and_legacy")
    run_team(out err code relay --cwd "${repo}" --editor unknown --task "x" -- "selected data.txt")
    if(NOT code STREQUAL "2")
        message(FATAL_ERROR "Expected invalid --editor to return 2, got ${code}\n${out}\n${err}")
    endif()
    run_team(out err code relay --cwd "${repo}" --reviewer unknown --task "x" -- "selected data.txt")
    if(NOT code STREQUAL "2")
        message(FATAL_ERROR "Expected invalid --reviewer to return 2, got ${code}\n${out}\n${err}")
    endif()
    run_team(out err code retry --cwd "${repo}" --reviewer unknown)
    if(NOT code STREQUAL "2")
        message(FATAL_ERROR "Expected invalid retry --reviewer to return 2, got ${code}\n${out}\n${err}")
    endif()

    # Legacy JSON record without editor/reviewer/editor_session_id/reviewer_session_id.
    execute_process(COMMAND "${GIT}" -C "${repo}" rev-parse --verify HEAD
                    OUTPUT_VARIABLE head_sha OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(legacy_id "20260101T120000-000000000-000")
    file(MAKE_DIRECTORY "${repo}/.git/team/runs")
    file(WRITE "${repo}/.git/team/runs/${legacy_id}.json"
"{\n"
"  \"run_id\": \"${legacy_id}\",\n"
"  \"status\": \"succeeded\",\n"
"  \"stage\": \"done\",\n"
"  \"task\": \"legacy task\",\n"
"  \"head\": \"${head_sha}\",\n"
"  \"codex_session_id\": \"legacy-codex\",\n"
"  \"claude_session_id\": \"legacy-claude\",\n"
"  \"error\": null,\n"
"  \"review\": \"Legacy OK\",\n"
"  \"created_at\": \"2026-01-01T12:00:00Z\",\n"
"  \"updated_at\": \"2026-01-01T12:00:05Z\",\n"
"  \"exit_code\": 0,\n"
"  \"retry_count\": 0,\n"
"  \"paths\": [\"selected data.txt\"]\n"
"}\n")

    run_team(out err code status --cwd "${repo}" --run "${legacy_id}")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "editor: codex"
       OR NOT out MATCHES "reviewer: claude"
       OR NOT out MATCHES "editor_session_id: legacy-codex"
       OR NOT out MATCHES "reviewer_session_id: legacy-claude"
       OR NOT out MATCHES "codex_session_id: legacy-codex"
       OR NOT out MATCHES "claude_session_id: legacy-claude"
       OR NOT out MATCHES "Claude Code review:\nLegacy OK")
        message(FATAL_ERROR "Legacy record compatibility failed (${code}):\n${out}\n${err}")
    endif()

elseif(CASE STREQUAL "agy_opencode_unicode")
    get_filename_component(mock_extension "${MOCK}" EXT)
    set(mock_dir "${CMAKE_CURRENT_BINARY_DIR}/multi-${CASE} 中文 路徑")
    file(MAKE_DIRECTORY "${mock_dir}")
    set(unicode_mock "${mock_dir}/模擬 CLI${mock_extension}")
    configure_file("${MOCK}" "${unicode_mock}" COPYONLY)
    set(ENV{TEAM_AGY} "${unicode_mock}")
    set(ENV{TEAM_OPENCODE} "${unicode_mock}")
    set(ENV{TEAM_AGY_MODEL} "模型 覆寫")
    set(ENV{TEAM_OPENCODE_MODEL} "模型 覆寫")

    run_team(out err code relay --cwd "${repo}" --editor agy --reviewer opencode --timeout-ms 5000
             --task [=[change the fixture & keep quotes "verbatim"]=] -- "selected data.txt")
    if(NOT code STREQUAL "0"
       OR NOT out MATCHES "agy conversation: agy-edit-1"
       OR NOT out MATCHES "OpenCode conversation: ses_oc_rev_1")
        message(FATAL_ERROR "Expected unicode agy->opencode success (0), got ${code}\n${out}\n${err}")
    endif()

else()
    message(FATAL_ERROR "Unknown multi_cli test case: ${CASE}")
endif()
