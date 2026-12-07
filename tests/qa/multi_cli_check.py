"""Independent QA acceptance suite for Milestone 2-2: four pluggable AI CLIs (codex/claude/agy/opencode)."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

FIXTURE_FILE = Path("資料") / "接力 樣本.txt"
BEFORE = "title = 多模型接力\nstatus = draft\nnote = 保留這一行\n".encode("utf-8")
AFTER = "title = 多模型接力\nstatus = ready\nnote = 保留這一行\n".encode("utf-8")
TASK = 'Set the fixture to ready; preserve "quotes", 中文 and LF.'

SESSIONS = {
    "codex": "qa-m22-codex-01",
    "claude": "qa-m22-claude-02",
    "agy": "qa-m22-agy-03",
    "opencode": "qa-m22-opencode-04",
}
REVIEWS = {
    "codex": "QA_M22_CODEX_REVIEW：唯讀審查完成",
    "claude": "QA_M22_CLAUDE_REVIEW：唯讀審查完成",
    "agy": "QA_M22_AGY_REVIEW：唯讀審查完成",
    "opencode": "QA_M22_OPENCODE_REVIEW：唯讀審查完成",
}


def require(cond, message):
    if not cond:
        raise AssertionError(message)


def run_git(repo, *args):
    proc = subprocess.run(
        ["git", "-C", str(repo), *args],
        stdin=subprocess.DEVNULL,
        capture_output=True,
        check=False,
    )
    require(
        proc.returncode == 0,
        f"git {' '.join(args)} failed ({proc.returncode}): {proc.stderr.decode('utf-8', 'replace')}",
    )
    return proc.stdout


def init_unicode_repo(base_dir):
    repo = base_dir / "測試 倉庫" / "中文 路徑"
    repo.mkdir(parents=True, exist_ok=True)
    run_git(repo, "init", "--quiet")
    target = repo / FIXTURE_FILE
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(BEFORE)
    run_git(repo, "add", "--", FIXTURE_FILE.as_posix())
    run_git(
        repo,
        "-c", "user.name=QA Fixture",
        "-c", "user.email=qa@example.invalid",
        "-c", "commit.gpgsign=false",
        "-c", "core.hooksPath=.git/no-hooks",
        "commit", "--quiet", "-m", "initial fixture",
    )
    return repo


def emit(**fields):
    sys.stdout.buffer.write(json.dumps(fields).encode("utf-8") + b"\n")
    sys.stdout.buffer.flush()


def detect_agent(args):
    if args and args[0] == "--ask-for-approval":
        return "codex", ("editor" if "workspace-write" in args else "reviewer")
    if args and args[0] == "-p":
        return "claude", ("editor" if "--permission-mode" in args else "reviewer")
    if args and args[0] == "--output-format" and "--mode" in args:
        return "agy", ("editor" if "accept-edits" in args else "reviewer")
    if args and args[0] == "run" and "--format" in args:
        return "opencode", ("editor" if "--auto" in args else "reviewer")
    raise AssertionError(f"Unrecognized CLI argv: {args}")


def provider_main():
    cfg = json.loads(Path(os.environ["QA_M22_CONFIG"]).read_bytes())
    evidence = Path(cfg["evidence"])
    repo = Path(cfg["repo"])
    if "QA_ARGC" in os.environ:
        args = [os.environ[f"QA_ARG_{i}"][1:] for i in range(1, int(os.environ["QA_ARGC"]))]
    else:
        args = sys.argv[1:]

    agent, role = detect_agent(args)
    count_file = evidence / f"{agent}_{role}.count"
    count = int(count_file.read_text(encoding="ascii")) if count_file.exists() else 0
    count += 1
    count_file.write_text(str(count), encoding="ascii")

    mode = cfg.get("modes", {}).get(f"{agent}:{role}", "ok")
    if mode == "forbid":
        print(f"QA_FORBIDDEN: {agent}:{role} must not be invoked", file=sys.stderr)
        return 99

    prompt = sys.stdin.buffer.read()

    if role == "editor":
        require(Path.cwd().samefile(repo), f"{agent} editor received wrong cwd")
        if agent == "codex":
            require(args == ["--ask-for-approval", "never", "exec", "--json", "--sandbox", "workspace-write", "-"], f"Bad codex editor args: {args}")
        elif agent == "claude":
            require(args == ["-p", "--output-format", "stream-json", "--verbose", "--permission-mode", "acceptEdits", "--allowedTools", "Edit,Write,Read"], f"Bad claude editor args: {args}")
        elif agent == "agy":
            require(args == ["--output-format", "stream-json", "--disable-slash-commands", "--mode", "accept-edits", "-p", "-"], f"Bad agy editor args: {args}")
        elif agent == "opencode":
            require(args == ["run", "--format", "json", "--archived", "--auto"], f"Bad opencode editor args: {args}")

        (repo / FIXTURE_FILE).write_bytes(AFTER)
        if agent == "codex":
            emit(type="thread.started", thread_id=SESSIONS[agent])
            emit(type="turn.completed")
        elif agent == "claude":
            emit(type="system", subtype="init", session_id=SESSIONS[agent], tools=["Edit", "Write", "Read"], mcp_servers=[])
            emit(type="result", subtype="success", is_error=False, session_id=SESSIONS[agent], result="edited")
        elif agent == "agy":
            emit(type="system", subtype="init", session_id=SESSIONS[agent])
            emit(type="result", subtype="success", is_error=False, session_id=SESSIONS[agent], result="edited")
        elif agent == "opencode":
            emit(type="step_start", sessionID=SESSIONS[agent])
            emit(type="step_finish", sessionID=SESSIONS[agent], part={"reason": "stop"})
        return 0

    # Reviewer role
    cwd = Path.cwd()
    require(not list(cwd.iterdir()) and not cwd.samefile(repo), f"{agent} reviewer cwd must be separate and empty")
    if agent == "codex":
        require(args == ["--ask-for-approval", "never", "exec", "--json", "--sandbox", "read-only", "--skip-git-repo-check", "-"], f"Bad codex reviewer args: {args}")
    elif agent == "claude":
        require(
            args[:14] == ["-p", "--output-format", "stream-json", "--verbose", "--restricted",
                          "--tools", "", "--strict-mcp-config", "--mcp-config",
                          '{"mcpServers":{}}', "--disallowedTools", "mcp__*",
                          "--disable-slash-commands", "--settings"]
            and json.loads(args[14]) == {"disableAllHooks": True},
            f"Bad claude reviewer args: {args}",
        )
    elif agent == "agy":
        require(args == ["--output-format", "stream-json", "--disable-slash-commands", "--mode", "plan", "-p", "-"], f"Bad agy reviewer args: {args}")
    elif agent == "opencode":
        require(args == ["run", "--format", "json", "--archived", "--agent", "plan"], f"Bad opencode reviewer args: {args}")

    marker = b"Selected Git diff:\n"
    idx = prompt.find(marker)
    require(idx != -1, f"{agent} reviewer prompt missing Selected Git diff marker")
    (evidence / f"{agent}_reviewer.diff.{count}").write_bytes(prompt[idx + len(marker):])

    if mode == "quota":
        print("Usage limit reached", file=sys.stderr)
        return 7

    if agent == "codex":
        emit(type="thread.started", thread_id=SESSIONS[agent])
        emit(type="item.completed", item={"type": "agent_message", "text": REVIEWS[agent]})
        emit(type="turn.completed")
    elif agent == "claude":
        emit(type="system", subtype="init", session_id=SESSIONS[agent], tools=[], mcp_servers=[])
        emit(type="result", subtype="success", is_error=False, session_id=SESSIONS[agent], result=REVIEWS[agent])
    elif agent == "agy":
        emit(type="system", subtype="init", session_id=SESSIONS[agent])
        emit(type="result", subtype="success", is_error=False, session_id=SESSIONS[agent], result=REVIEWS[agent])
    elif agent == "opencode":
        emit(type="step_start", sessionID=SESSIONS[agent])
        emit(type="text", sessionID=SESSIONS[agent], part={"text": REVIEWS[agent]})
        emit(type="step_finish", sessionID=SESSIONS[agent], part={"reason": "stop"})
    return 0


def run_team(team, env_bins, cfg_path, cfg, *args):
    cfg_path.write_text(json.dumps(cfg), encoding="utf-8")
    env = dict(
        os.environ,
        QA_PYTHON=sys.executable,
        QA_SCRIPT=str(Path(__file__).resolve()),
        QA_M22_CONFIG=str(cfg_path),
    )
    for k in ("TEAM_CODEX_MODEL", "TEAM_CLAUDE_MODEL", "TEAM_AGY_MODEL", "TEAM_OPENCODE_MODEL"):
        env.pop(k, None)
    env.update(env_bins)
    proc = subprocess.run(
        [str(team), *args],
        env=env,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        timeout=25,
        check=False,
    )
    return (
        proc.returncode,
        proc.stdout.decode("utf-8", "replace"),
        proc.stderr.decode("utf-8", "replace"),
    )


def extract_run_id(stderr_text):
    m = re.search(r"team: run ([0-9]+T[0-9]+-[0-9]+-[0-9]+)", stderr_text)
    require(m is not None, f"Missing run_id in stderr: {stderr_text!r}")
    return m.group(1)


def check_combo(team, mock, editor, reviewer, custom_bins=None):
    with tempfile.TemporaryDirectory(prefix=f"qa-m22-{editor}-{reviewer}-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {}}
        bins = {
            "TEAM_CODEX": str(mock),
            "TEAM_CLAUDE": str(mock),
            "TEAM_AGY": str(mock),
            "TEAM_OPENCODE": str(mock),
        }
        if custom_bins:
            bins.update(custom_bins)

        rc, out, err = run_team(
            team, bins, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--editor", editor, "--reviewer", reviewer,
            "--timeout-ms", "8000", "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 0, f"[{editor}->{reviewer}] relay failed ({rc}): {err}\n{out}")
        run_id = extract_run_id(err)
        expected_diff = run_git(repo, "diff", "--no-ext-diff", "HEAD", "--", FIXTURE_FILE.as_posix())
        require((evidence / f"{reviewer}_reviewer.diff.1").read_bytes() == expected_diff, "Diff mismatch")
        require(SESSIONS[editor] in out and SESSIONS[reviewer] in out and REVIEWS[reviewer] in out, f"Missing output:\n{out}")

        # Verify persisted JSON fields
        git_dir = Path(run_git(repo, "rev-parse", "--git-dir").decode("utf-8").strip())
        if not git_dir.is_absolute():
            git_dir = repo / git_dir
        rec = json.loads((git_dir / "team" / "runs" / f"{run_id}.json").read_text(encoding="utf-8"))
        require(rec["editor"] == editor and rec["reviewer"] == reviewer, f"Bad record agents: {rec}")
        require(rec["editor_session_id"] == SESSIONS[editor] and rec["reviewer_session_id"] == SESSIONS[reviewer], f"Bad record IDs: {rec}")

        rc, st_out, st_err = run_team(team, bins, cfg_path, cfg, "status", "--cwd", str(repo))
        require(rc == 0, f"status failed: {st_err}")
        for needle in [
            f"editor: {editor}",
            f"reviewer: {reviewer}",
            f"editor_session_id: {SESSIONS[editor]}",
            f"reviewer_session_id: {SESSIONS[reviewer]}",
            "status: succeeded",
        ]:
            require(needle in st_out, f"status missing {needle!r}:\n{st_out}")


def check_retry_switch_reviewer(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m22-switch-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {"claude:reviewer": "quota"}}
        bins = {
            "TEAM_CODEX": str(mock),
            "TEAM_CLAUDE": str(mock),
            "TEAM_AGY": str(mock),
            "TEAM_OPENCODE": str(mock),
        }

        rc, out, err = run_team(
            team, bins, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--editor", "codex", "--reviewer", "claude",
            "--timeout-ms", "8000", "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 127, f"expected quota exit 127, got {rc}: {err}")
        run_id = extract_run_id(err)
        expected_diff = run_git(repo, "diff", "--no-ext-diff", "HEAD", "--", FIXTURE_FILE.as_posix())

        # Switch reviewer to opencode on retry; forbid codex and claude
        cfg["modes"] = {"codex:editor": "forbid", "claude:reviewer": "forbid", "opencode:reviewer": "ok"}
        rc, out, err = run_team(
            team, bins, cfg_path, cfg,
            "retry", "--cwd", str(repo), "--reviewer", "opencode", "--timeout-ms", "8000",
        )
        require(rc == 0, f"retry --reviewer opencode failed ({rc}): {err}\n{out}")
        require((evidence / "codex_editor.count").read_text(encoding="ascii") == "1", "Editor MUST NOT re-run on retry")
        require((repo / FIXTURE_FILE).read_bytes() == AFTER, "Editor changes not preserved")
        require((evidence / "opencode_reviewer.diff.1").read_bytes() == expected_diff, "OpenCode reviewer diff mismatch")
        require(SESSIONS["opencode"] in out and REVIEWS["opencode"] in out, f"Missing opencode output:\n{out}")

        rc, st_out, st_err = run_team(team, bins, cfg_path, cfg, "status", "--cwd", str(repo), "--run", run_id)
        require(rc == 0, f"status --run failed: {st_err}")
        for needle in [
            f"run_id: {run_id}",
            "status: succeeded",
            "editor: codex",
            "reviewer: opencode",
            f"editor_session_id: {SESSIONS['codex']}",
            f"reviewer_session_id: {SESSIONS['opencode']}",
            "retry_count: 1",
            REVIEWS["opencode"],
        ]:
            require(needle in st_out, f"status --run missing {needle!r}:\n{st_out}")


def check_invalid_agents_and_legacy_record(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m22-edge-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {}}
        bins = {
            "TEAM_CODEX": str(mock),
            "TEAM_CLAUDE": str(mock),
            "TEAM_AGY": str(mock),
            "TEAM_OPENCODE": str(mock),
        }

        rc, _, _ = run_team(team, bins, cfg_path, cfg, "relay", "--cwd", str(repo), "--editor", "bogus", "--task", TASK, "--", FIXTURE_FILE.as_posix())
        require(rc == 2, f"Invalid --editor expected exit 2, got {rc}")
        rc, _, _ = run_team(team, bins, cfg_path, cfg, "relay", "--cwd", str(repo), "--reviewer", "bogus", "--task", TASK, "--", FIXTURE_FILE.as_posix())
        require(rc == 2, f"Invalid --reviewer expected exit 2, got {rc}")
        rc, _, _ = run_team(team, bins, cfg_path, cfg, "retry", "--cwd", str(repo), "--reviewer", "bogus")
        require(rc == 2, f"Invalid retry --reviewer expected exit 2, got {rc}")

        # Legacy record compatibility (only codex_session_id / claude_session_id, no editor/reviewer keys)
        git_dir = Path(run_git(repo, "rev-parse", "--git-dir").decode("utf-8").strip())
        if not git_dir.is_absolute():
            git_dir = repo / git_dir
        runs_dir = git_dir / "team" / "runs"
        runs_dir.mkdir(parents=True, exist_ok=True)
        legacy_id = "20261207T120000-000000001-000"
        head_sha = run_git(repo, "rev-parse", "HEAD").decode("ascii").strip()
        legacy_json = {
            "run_id": legacy_id,
            "status": "succeeded",
            "stage": "done",
            "head": head_sha,
            "task": TASK,
            "paths": [FIXTURE_FILE.as_posix()],
            "codex_session_id": "legacy-codex-99",
            "claude_session_id": "legacy-claude-88",
            "exit_code": 0,
            "retry_count": 0,
            "error": "",
            "review": "LEGACY_REVIEW_OK",
            "created_at": "2026-12-07T12:00:00Z",
            "updated_at": "2026-12-07T12:00:05Z",
        }
        (runs_dir / f"{legacy_id}.json").write_text(json.dumps(legacy_json), encoding="utf-8")
        (git_dir / "team" / "latest").write_text(legacy_id + "\n", encoding="ascii")

        rc, st_out, st_err = run_team(team, bins, cfg_path, cfg, "status", "--cwd", str(repo), "--run", legacy_id)
        require(rc == 0, f"legacy status failed ({rc}): {st_err}")
        for needle in [
            f"run_id: {legacy_id}",
            "editor: codex",
            "reviewer: claude",
            "legacy-codex-99",
            "legacy-claude-88",
            "LEGACY_REVIEW_OK",
        ]:
            require(needle in st_out, f"legacy status missing {needle!r}:\n{st_out}")


def check_windows_unicode_bins(team, mock):
    if os.name != "nt":
        return
    with tempfile.TemporaryDirectory(prefix="qa-m22-winbin-") as tmp:
        u_dir = Path(tmp) / "中文 路徑"
        u_dir.mkdir(parents=True, exist_ok=True)
        agy_bin = u_dir / "模擬 AGY.exe"
        oc_bin = u_dir / "模擬 OpenCode.exe"
        shutil.copy2(mock, agy_bin)
        shutil.copy2(mock, oc_bin)
        check_combo(team, mock, "agy", "opencode", custom_bins={"TEAM_AGY": str(agy_bin), "TEAM_OPENCODE": str(oc_bin)})


def main():
    if "QA_M22_CONFIG" in os.environ:
        return provider_main()

    parser = argparse.ArgumentParser(description="Milestone 2-2 independent QA acceptance tests.")
    parser.add_argument("--team", required=True)
    parser.add_argument("--mock", required=True)
    args = parser.parse_args()

    tests = [
        ("combo-agy-to-opencode", lambda: check_combo(args.team, args.mock, "agy", "opencode")),
        ("combo-opencode-to-claude", lambda: check_combo(args.team, args.mock, "opencode", "claude")),
        ("combo-claude-to-codex", lambda: check_combo(args.team, args.mock, "claude", "codex")),
        ("retry-switch-claude-to-opencode", lambda: check_retry_switch_reviewer(args.team, args.mock)),
        ("invalid-agents-and-legacy-record", lambda: check_invalid_agents_and_legacy_record(args.team, args.mock)),
    ]
    if os.name == "nt":
        tests.append(("windows-unicode-agy-and-opencode-paths", lambda: check_windows_unicode_bins(args.team, args.mock)))

    passed = 0
    for name, fn in tests:
        try:
            fn()
            print(f"PASS {name}")
            passed += 1
        except Exception as exc:
            print(f"FAIL {name}: {exc}")
    print(f"{passed}/{len(tests)} passed")
    return 0 if passed == len(tests) else 1


if __name__ == "__main__":
    raise SystemExit(main())
