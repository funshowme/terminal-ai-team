"""Independent QA acceptance suite for Milestone 2-1: task records, team status, and team retry."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

FIXTURE_FILE = Path("資料") / "接力 樣本.txt"
BEFORE = "title = 接力測資\nstatus = draft\nnote = 保留這一行\n".encode("utf-8")
AFTER = "title = 接力測資\nstatus = ready\nnote = 保留這一行\n".encode("utf-8")
TASK = 'Set the fixture to ready; preserve "quotes", 中文 and LF.'
CODEX_SESSION = "qa-codex-m21-0021"
CLAUDE_SESSION = "qa-claude-m21-0042"
REVIEW = "QA_M21_REVIEW：唯讀重試審查已完成"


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


def provider_main():
    cfg = json.loads(Path(os.environ["QA_M21_CONFIG"]).read_bytes())
    evidence = Path(cfg["evidence"])
    repo = Path(cfg["repo"])
    if "QA_ARGC" in os.environ:
        args = [os.environ[f"QA_ARG_{i}"][1:] for i in range(1, int(os.environ["QA_ARGC"]))]
    else:
        args = sys.argv[1:]
    stage = "claude" if args and args[0] == "-p" else "codex"
    count_file = evidence / f"{stage}.count"
    count = int(count_file.read_text(encoding="ascii")) if count_file.exists() else 0
    count += 1
    count_file.write_text(str(count), encoding="ascii")

    prompt = sys.stdin.buffer.read()
    mode = cfg[f"{stage}_mode"]
    if mode == "forbid":
        print(f"QA_FORBIDDEN: {stage} must not be invoked", file=sys.stderr)
        return 99

    if stage == "codex":
        require(Path.cwd().samefile(repo), "Codex received wrong cwd")
        require(
            args == ["--ask-for-approval", "never", "exec", "--json", "--sandbox",
                     "workspace-write", "--model", "qa-codex-model", "-"],
            f"Unexpected Codex args: {args}",
        )
        emit(type="thread.started", thread_id=CODEX_SESSION)
        if mode == "fail":
            emit(type="turn.failed", error={"message": "QA codex failure"})
            return 7
        (repo / FIXTURE_FILE).write_bytes(AFTER)
        emit(type="turn.completed")
        return 0

    # Claude stage
    cwd = Path.cwd()
    require(not list(cwd.iterdir()) and not cwd.samefile(repo), "Claude cwd must be separate and empty")
    require(
        args[:14] == ["-p", "--output-format", "stream-json", "--verbose", "--restricted",
                      "--tools", "", "--strict-mcp-config", "--mcp-config",
                      '{"mcpServers":{}}', "--disallowedTools", "mcp__*",
                      "--disable-slash-commands", "--settings"],
        f"Unexpected Claude isolation args: {args[:14]}",
    )
    require(
        json.loads(args[14]) == {"disableAllHooks": True}
        and args[15] == "--system-prompt" and "Do not use tools" in args[16]
        and args[17:] == ["--model", "qa-claude-model"],
        f"Unexpected Claude tail args: {args[14:]}",
    )
    header = f"Requested change (context):\n{TASK}\n\nSelected Git diff:\n".encode("utf-8")
    require(prompt.startswith(header), "Claude prompt header mismatch")
    (evidence / f"claude.diff.{count}").write_bytes(prompt[len(header):])
    emit(type="system", subtype="init", session_id=CLAUDE_SESSION, tools=[], mcp_servers=[])
    if mode == "auth":
        print("Not logged in", file=sys.stderr)
        return 7
    if mode == "quota":
        print("Usage limit reached", file=sys.stderr)
        return 7
    if mode == "error":
        emit(type="result", subtype="error", is_error=True, session_id=CLAUDE_SESSION, result="review error")
        return 7
    emit(type="result", subtype="success", is_error=False, session_id=CLAUDE_SESSION, result=REVIEW)
    return 0


def run_team(team, mock, cfg_path, cfg, *args):
    cfg_path.write_text(json.dumps(cfg), encoding="utf-8")
    env = dict(
        os.environ,
        TEAM_CODEX=str(mock),
        TEAM_CLAUDE=str(mock),
        TEAM_CODEX_MODEL="qa-codex-model",
        TEAM_CLAUDE_MODEL="qa-claude-model",
        QA_PYTHON=sys.executable,
        QA_SCRIPT=str(Path(__file__).resolve()),
        QA_M21_CONFIG=str(cfg_path),
    )
    proc = subprocess.run(
        [str(team), *args],
        env=env,
        stdin=subprocess.DEVNULL,
        capture_output=True,
        timeout=20,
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


def check_review_failure_and_retry(team, mock, fail_mode, expected_exit):
    with tempfile.TemporaryDirectory(prefix=f"qa-m21-{fail_mode}-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {
            "repo": str(repo),
            "evidence": str(evidence),
            "codex_mode": "ok",
            "claude_mode": fail_mode,
        }

        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--timeout-ms", "8000",
            "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == expected_exit, f"[{fail_mode}] expected relay exit {expected_exit}, got {rc}: {err}")
        run_id = extract_run_id(err)

        # Verify repo git status is NOT polluted by task records
        porcelain = run_git(repo, "status", "--porcelain=v1").decode("utf-8", "replace")
        require("team" not in porcelain and ".json" not in porcelain, f"git status polluted: {porcelain!r}")
        lines = [ln for ln in porcelain.splitlines() if ln.strip()]
        require(len(lines) == 1 and lines[0].startswith(" M "), f"Unexpected git status lines: {lines!r}")

        git_dir = Path(run_git(repo, "rev-parse", "--git-dir").decode("utf-8").strip())
        if not git_dir.is_absolute():
            git_dir = repo / git_dir
        require((git_dir / "team" / "latest").is_file(), "Missing <git-dir>/team/latest")
        require((git_dir / "team" / "runs" / f"{run_id}.json").is_file(), "Missing persisted run JSON")

        expected_diff = run_git(repo, "diff", "--no-ext-diff", "HEAD", "--", FIXTURE_FILE.as_posix())
        require((evidence / "codex.count").read_text(encoding="ascii") == "1", "Codex should have run once")

        # Verify team status --cwd REPO
        rc, out, err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo))
        require(rc == 0, f"status failed ({rc}): {err}")
        for needle in [
            f"run_id: {run_id}",
            "status: review_failed",
            f"  path: {FIXTURE_FILE.as_posix()}",
            f"codex_session_id: {CODEX_SESSION}",
            "retryable: yes",
        ]:
            require(needle in out, f"status missing {needle!r}:\n{out}")

        # Retry: forbid Codex, allow Claude
        cfg["codex_mode"] = "forbid"
        cfg["claude_mode"] = "ok"
        rc, out, err = run_team(team, mock, cfg_path, cfg, "retry", "--cwd", str(repo))
        require(rc == 0, f"[{fail_mode}] retry failed ({rc}): {err}\n{out}")
        require((evidence / "codex.count").read_text(encoding="ascii") == "1", "Codex MUST NOT be called on retry")
        require((repo / FIXTURE_FILE).read_bytes() == AFTER, "Codex edit was not preserved")
        require((evidence / "claude.diff.2").read_bytes() == expected_diff, "Claude diff bytes mismatch on retry")
        require(CLAUDE_SESSION in out and REVIEW in out, f"Missing output on retry:\n{out}")

        # Verify team status summary and --run ID
        rc, out, err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo))
        require(rc == 0, f"status after retry failed ({rc}): {err}")
        for needle in [
            f"run_id: {run_id}",
            "status: succeeded",
            "retry_count: 1",
            f"codex_session_id: {CODEX_SESSION}",
            f"claude_session_id: {CLAUDE_SESSION}",
            "retryable: no",
        ]:
            require(needle in out, f"status summary after retry missing {needle!r}:\n{out}")

        rc, out, err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo), "--run", run_id)
        require(rc == 0, f"status --run failed ({rc}): {err}")
        for needle in [
            f"run_id: {run_id}",
            "status: succeeded",
            "retry_count: 1",
            f"codex_session_id: {CODEX_SESSION}",
            f"claude_session_id: {CLAUDE_SESSION}",
            REVIEW,
        ]:
            require(needle in out, f"status --run missing {needle!r}:\n{out}")

        # Reject retrying a succeeded run
        cfg["codex_mode"] = "forbid"
        cfg["claude_mode"] = "forbid"
        rc, out, err = run_team(team, mock, cfg_path, cfg, "retry", "--cwd", str(repo))
        require(rc != 0, f"retry on succeeded run must fail, got {rc}")
        require((evidence / "codex.count").read_text(encoding="ascii") == "1", "Codex ran on rejected retry")
        require((evidence / "claude.count").read_text(encoding="ascii") == "2", "Claude ran on rejected retry")


def check_reject_edit_failed_and_unknown(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m21-reject-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {
            "repo": str(repo),
            "evidence": str(evidence),
            "codex_mode": "fail",
            "claude_mode": "forbid",
        }

        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--timeout-ms", "8000",
            "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 1, f"expected edit_failed exit 1, got {rc}: {err}")
        require(not (evidence / "claude.count").exists(), "Claude must not run when Codex fails")

        rc, out, err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo))
        require(rc == 0 and "status: edit_failed" in out and "retryable: no" in out, f"Bad edit_failed status:\n{out}")

        cfg["codex_mode"] = "forbid"
        rc, out, err = run_team(team, mock, cfg_path, cfg, "retry", "--cwd", str(repo))
        require(rc != 0, f"retry on edit_failed must fail, got {rc}")
        require((evidence / "codex.count").read_text(encoding="ascii") == "1", "Codex ran on edit_failed retry")
        require(not (evidence / "claude.count").exists(), "Claude ran on edit_failed retry")

        # Unknown --run ID
        rc, out, err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo), "--run", "20260101T000000-000000000-999")
        require(rc == 1, f"status --run unknown expected 1, got {rc}")
        rc, out, err = run_team(team, mock, cfg_path, cfg, "retry", "--cwd", str(repo), "--run", "20260101T000000-000000000-999")
        require(rc != 0, f"retry --run unknown expected non-zero, got {rc}")


def check_reject_head_changed(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m21-head-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {
            "repo": str(repo),
            "evidence": str(evidence),
            "codex_mode": "ok",
            "claude_mode": "auth",
        }

        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--timeout-ms", "8000",
            "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 126, f"expected relay 126, got {rc}")

        # Advance HEAD with a new commit
        (repo / "extra.txt").write_text("new commit\n", encoding="utf-8")
        run_git(repo, "add", "extra.txt")
        run_git(
            repo,
            "-c", "user.name=QA Fixture",
            "-c", "user.email=qa@example.invalid",
            "-c", "commit.gpgsign=false",
            "-c", "core.hooksPath=.git/no-hooks",
            "commit", "--quiet", "-m", "move HEAD",
        )

        cfg["codex_mode"] = "forbid"
        cfg["claude_mode"] = "forbid"
        rc, out, err = run_team(team, mock, cfg_path, cfg, "retry", "--cwd", str(repo))
        require(rc != 0, f"retry after HEAD changed must fail, got {rc}")
        require("HEAD" in err, f"expected HEAD mismatch diagnostic, got: {err!r}")
        require((evidence / "codex.count").read_text(encoding="ascii") == "1", "Codex ran after HEAD changed")
        require((evidence / "claude.count").read_text(encoding="ascii") == "1", "Claude ran after HEAD changed")


def main():
    if "QA_M21_CONFIG" in os.environ:
        return provider_main()

    parser = argparse.ArgumentParser(description="Milestone 2-1 independent QA acceptance tests.")
    parser.add_argument("--team", required=True)
    parser.add_argument("--mock", required=True)
    args = parser.parse_args()

    tests = [
        ("review-auth-then-retry+unicode+reject-succeeded",
         lambda: check_review_failure_and_retry(args.team, args.mock, "auth", 126)),
        ("review-quota-then-retry+unicode",
         lambda: check_review_failure_and_retry(args.team, args.mock, "quota", 127)),
        ("review-error-then-retry+unicode",
         lambda: check_review_failure_and_retry(args.team, args.mock, "error", 1)),
        ("reject-edit-failed-and-unknown-run",
         lambda: check_reject_edit_failed_and_unknown(args.team, args.mock)),
        ("reject-head-changed",
         lambda: check_reject_head_changed(args.team, args.mock)),
    ]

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
