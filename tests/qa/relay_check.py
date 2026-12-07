"""Run the relay acceptance checks, using only disposable Git repositories."""

import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
FIXTURE_FILE = Path("資料") / "接力 樣本.txt"
BEFORE = "問候\nstatus = draft\n保留最後一行\n".encode()
AFTER = "問候\nstatus = ready\n保留最後一行\n".encode()
SESSION = {"codex": "qa-codex-session-0021", "claude": "qa-claude-session-0042"}
REVIEW = "QA_REVIEW_0042：唯讀審查已完成"
TIMEOUT_MS = 1500
SURVIVE_SECONDS = 3

CASES = {
    "success": ("claude", "ok"),
    "codex-fail": ("codex", "failed"),
    **{f"{stage}-{status}": (stage, status)
       for stage in SESSION
       for status in ("not-logged-in", "quota", "timeout", "cancelled")},
}


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def git(repo, *args):
    return subprocess.check_output(["git", "-C", str(repo), *args])


def git_diff(repo):
    # The relay fixture has one unstaged tracked edit. Compare bytes, including
    # line endings, rather than parsing or reformatting the patch.
    return git(repo, "--literal-pathspecs", "diff", "--no-ext-diff",
               "--no-textconv", "--no-color", "--no-renames", "--submodule=short",
               "HEAD", "--", FIXTURE_FILE.as_posix())


def snapshot(repo):
    files = {
        path.relative_to(repo).as_posix(): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in repo.rglob("*")
        if path.is_file() and ".git" not in path.relative_to(repo).parts
    }
    return {
        "files": files,
        "head": git(repo, "rev-parse", "HEAD").decode().strip(),
        "index": git(repo, "ls-files", "--stage", "-z").hex(),
        "refs": git(repo, "for-each-ref").hex(),
        "status": git(repo, "status", "--porcelain=v1", "-z",
                      "--untracked-files=all", "--ignored").hex(),
        "config": (repo / ".git" / "config").read_bytes().hex(),
    }


def init_repo(repo, content):
    repo.mkdir()
    file = repo / FIXTURE_FILE
    file.parent.mkdir()
    file.write_bytes(content)
    git(repo, "init", "--quiet", "--template=")
    git(repo, "config", "--local", "user.name", "Terminal AI Team QA")
    git(repo, "config", "--local", "user.email", "fixture@example.invalid")
    git(repo, "config", "--local", "commit.gpgSign", "false")
    git(repo, "config", "--local", "core.autocrlf", "false")
    git(repo, "config", "--local", "core.quotePath", "true")
    git(repo, "add", "--", ".")
    git(repo, "commit", "--quiet", "-m", "Seed disposable test repository")


def invoke(adapter, manifest, case_dir, cancel_stage):
    with (case_dir / "terminal.stdout").open("wb") as stdout, \
         (case_dir / "terminal.stderr").open("wb") as stderr:
        process = subprocess.Popen([*adapter, str(manifest)], stdin=subprocess.DEVNULL,
                                   stdout=stdout, stderr=stderr, cwd=case_dir)
        try:
            if cancel_stage:
                ready = case_dir / f"{cancel_stage}.ready"
                deadline = time.monotonic() + 8
                while not ready.exists():
                    require(process.poll() is None, f"{cancel_stage} exited before cancellation")
                    require(time.monotonic() < deadline, f"{cancel_stage} never became ready")
                    time.sleep(0.02)
                (case_dir / "cancel.request").touch()
            process.wait(timeout=25)
            if process.returncode != 0:
                stderr.flush()
                diagnostic = (case_dir / "terminal.stderr").read_bytes().decode("utf-8", errors="replace")
                last_line = next((line for line in reversed(diagnostic.splitlines()) if line.strip()), "")
                raise AssertionError(f"Adapter exit {process.returncode}: {last_line}")
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    return (case_dir / "terminal.stdout").read_bytes().decode("utf-8", errors="replace")


def check_case(adapter, root, name, stage, outcome):
    case_dir = root / name
    case_dir.mkdir()
    repo = case_dir / "中文 測試 repo"
    expected_repo = case_dir / "獨立 預期 repo"
    init_repo(repo, BEFORE)
    initial = snapshot(repo)
    init_repo(expected_repo, BEFORE)
    (expected_repo / FIXTURE_FILE).write_bytes(AFTER)
    expected_diff = git_diff(expected_repo)
    expected_worktree = snapshot(expected_repo)
    manifest = case_dir / "request.json"
    manifest.write_text(json.dumps({
        "case": name,
        "repo": str(repo),
        "evidence": str(case_dir),
        "timeout_ms": TIMEOUT_MS,
        "cancel_request": str(case_dir / "cancel.request"),
    }, ensure_ascii=False), encoding="utf-8")

    terminal = invoke(adapter, manifest, case_dir, stage if outcome == "cancelled" else None)
    result = json.loads((case_dir / "result.json").read_text(encoding="utf-8"))
    require(result.get("status") == outcome, f"Expected {outcome}, got {result.get('status')}")
    require(result.get("stage") == stage, f"Expected terminal stage {stage}")
    require((case_dir / "codex.ready").is_file(), "Codex did not start")
    require(result.get("terminal_ok") is (outcome == "ok"), "Wrong Terminal success status")

    if stage == "codex":
        require(not (case_dir / "claude.ready").exists(), "Claude started after Codex failed")
        require(not (case_dir / "claude.diff").exists(), "Claude received a patch after Codex failed")
        require(snapshot(repo) == initial, "A failed fixture unexpectedly changed the repository")
    else:
        require((case_dir / "claude.ready").is_file(), "Claude did not start")
        captured = (case_dir / "claude.diff").read_bytes()
        require(captured == expected_diff, "Claude did not receive the exact expected diff bytes")
        before_review = json.loads((case_dir / "claude.before.json").read_text(encoding="utf-8"))
        for key in ("files", "index", "status"):
            require(before_review[key] == expected_worktree[key], f"Unexpected Codex edit in {key}")
        for key in ("head", "refs", "config"):
            require(before_review[key] == initial[key], f"Codex changed {key}")
        require(snapshot(repo) == before_review, "Claude modified Git or the worktree")
        require(SESSION["codex"] in terminal, "Codex session ID not displayed")

    if outcome == "ok":
        for marker in (SESSION["claude"], REVIEW):
            require(marker in terminal, f"Terminal did not display {marker}")
    else:
        diagnostic = result.get("diagnostic")
        stderr = (case_dir / "terminal.stderr").read_bytes().decode("utf-8", errors="replace")
        require(isinstance(diagnostic, str) and diagnostic.strip()
                and (diagnostic in terminal or diagnostic in stderr),
                "Expected a nonempty diagnostic displayed by Terminal")
        require(REVIEW not in terminal, "Terminal displayed review success after a failure")

    if outcome in ("timeout", "cancelled"):
        # The timestamp is emitted by the mock provider, not the adapter.
        ready_time = float((case_dir / f"{stage}.ready").read_text(encoding="ascii"))
        time.sleep(max(0, ready_time + SURVIVE_SECONDS + 0.25 - time.time()))
        require(not (case_dir / f"{stage}.survived").exists(),
                f"{stage} kept running after {outcome}")


def isolate_git_environment():
    # A Git hook may inherit GIT_DIR or GIT_INDEX_FILE pointing outside the fixture.
    for name in list(os.environ):
        if name.upper().startswith("GIT_"):
            del os.environ[name]
    os.environ["GIT_CONFIG_NOSYSTEM"] = "1"
    os.environ["GIT_CONFIG_GLOBAL"] = os.devnull
    os.environ["GIT_ATTR_NOSYSTEM"] = "1"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--case", action="append", choices=CASES)
    parser.add_argument("--self-test", action="store_true", help="test the harness, not Terminal")
    parser.add_argument("--adapter", nargs=argparse.REMAINDER,
                        help="external adapter argv; put this option last")
    options = parser.parse_args()
    if options.self_test == bool(options.adapter):
        parser.error("choose exactly one of --self-test or --adapter")
    adapter = options.adapter or [sys.executable, "-B", str(HERE / "mock_relay.py"), "relay"]
    if not Path(adapter[0]).is_absolute():
        parser.error("use an absolute executable path for --adapter")
    cases = options.case or list(CASES)
    isolate_git_environment()
    print("HARNESS SELF-TEST (no Terminal integration)" if options.self_test
          else "TERMINAL RELAY ACCEPTANCE (adapter required)", flush=True)
    failures = 0
    with tempfile.TemporaryDirectory(prefix="team-qa-") as temp, \
         concurrent.futures.ThreadPoolExecutor(max_workers=4) as workers:
        jobs = {workers.submit(check_case, adapter, Path(temp), name, *CASES[name]): name
                for name in dict.fromkeys(cases)}
        for job in concurrent.futures.as_completed(jobs):
            name = jobs[job]
            try:
                job.result()
                print(f"PASS {name}")
            except (AssertionError, OSError, ValueError, subprocess.SubprocessError) as error:
                failures += 1
                print(f"FAIL {name}: {error}", file=sys.stderr)
    print(f"{len(jobs) - failures}/{len(jobs)} passed")
    return 1 if failures else 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stderr.reconfigure(encoding="utf-8")
    raise SystemExit(main())
