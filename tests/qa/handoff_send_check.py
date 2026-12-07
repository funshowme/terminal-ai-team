"""Independent QA acceptance suite for Milestone 3-1: bounded reviewer handoffs and team send follow-ups."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

FIXTURE_FILE = Path("資料") / "交接 樣本.txt"
BEFORE = "title = 主動交接\nstatus = draft\nnote = 保留這一行\n".encode("utf-8")
ROUND1 = "title = 主動交接\nstatus = round1\nnote = 保留這一行\n".encode("utf-8")
ROUND2 = "title = 主動交接\nstatus = round2\nnote = 保留這一行\n".encode("utf-8")
FOLLOWUP = "title = 主動交接\nstatus = followup\nnote = 保留這一行\n".encode("utf-8")
TASK = 'Update status for handoff test; keep 中文 and LF.'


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
    repo = base_dir / "交接 測試" / "中文 路徑"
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
    cfg = json.loads(Path(os.environ["QA_M31_CONFIG"]).read_bytes())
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

    prompt = sys.stdin.buffer.read().decode("utf-8", "replace")
    (evidence / f"{agent}_{role}_{count}.prompt").write_text(prompt, encoding="utf-8")

    scenario = cfg["scenario"]
    sid = f"qa-m31-{agent}-{role}-{count}"

    if role == "editor":
        require(Path.cwd().samefile(repo), f"{agent} editor wrong cwd")
        if scenario == "followup_edit":
            (repo / FIXTURE_FILE).write_bytes(FOLLOWUP)
        elif agent == "opencode":
            (repo / FIXTURE_FILE).write_bytes(ROUND2)
        else:
            (repo / FIXTURE_FILE).write_bytes(ROUND1)

        if agent == "codex":
            emit(type="thread.started", thread_id=sid)
            emit(type="turn.completed")
        elif agent == "opencode":
            emit(type="step_start", sessionID=sid)
            emit(type="step_finish", sessionID=sid, part={"reason": "stop"})
        elif agent == "agy":
            emit(type="system", subtype="init", session_id=sid)
            emit(type="result", subtype="success", is_error=False, session_id=sid, result="edited")
        else:
            emit(type="system", subtype="init", session_id=sid, tools=["Edit", "Write", "Read"], mcp_servers=[])
            emit(type="result", subtype="success", is_error=False, session_id=sid, result="edited")
        return 0

    # Reviewer role
    cwd = Path.cwd()
    require(not list(cwd.iterdir()) and not cwd.samefile(repo), f"{agent} reviewer cwd not empty/separate")
    if scenario == "handoff_pass":
        if count == 1:
            review = "Need opencode refinement.\nHANDOFF: @opencode 把 status 改成 round2 並保留換行\n"
        else:
            review = "QA_M31_PASS：第 2 輪 opencode 修正已通過審查。"
    elif scenario == "handoff_limit":
        review = f"Round {count} still needs changes.\nHANDOFF: @opencode 繼續修正第 {count + 1} 輪\n"
    elif scenario == "followup_edit":
        review = f"QA_M31_FOLLOWUP_OK：已審查補充指示（{agent}）。"
    else:
        review = "QA_M31_ROUND1_OK：初版審查通過。"

    if agent == "claude":
        emit(type="system", subtype="init", session_id=sid, tools=[], mcp_servers=[])
        emit(type="result", subtype="success", is_error=False, session_id=sid, result=review)
    elif agent == "agy":
        emit(type="system", subtype="init", session_id=sid)
        emit(type="result", subtype="success", is_error=False, session_id=sid, result=review)
    elif agent == "opencode":
        emit(type="step_start", sessionID=sid)
        emit(type="text", sessionID=sid, part={"text": review})
        emit(type="step_finish", sessionID=sid, part={"reason": "stop"})
    else:
        emit(type="thread.started", thread_id=sid)
        emit(type="item.completed", item={"type": "agent_message", "text": review})
        emit(type="turn.completed")
    return 0


def run_team(team, mock, cfg_path, cfg, *args):
    cfg_path.write_text(json.dumps(cfg), encoding="utf-8")
    env = dict(
        os.environ,
        TEAM_CODEX=str(mock),
        TEAM_CLAUDE=str(mock),
        TEAM_AGY=str(mock),
        TEAM_OPENCODE=str(mock),
        QA_PYTHON=sys.executable,
        QA_SCRIPT=str(Path(__file__).resolve()),
        QA_M31_CONFIG=str(cfg_path),
    )
    for k in ("TEAM_CODEX_MODEL", "TEAM_CLAUDE_MODEL", "TEAM_AGY_MODEL", "TEAM_OPENCODE_MODEL"):
        env.pop(k, None)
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


def load_record(repo, run_id):
    git_dir = Path(run_git(repo, "rev-parse", "--git-dir").decode("utf-8").strip())
    if not git_dir.is_absolute():
        git_dir = repo / git_dir
    return json.loads((git_dir / "team" / "runs" / f"{run_id}.json").read_text(encoding="utf-8"))


def check_handoff_pass(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m31-pass-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "scenario": "handoff_pass"}

        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--max-rounds", "3", "--timeout-ms", "8000",
            "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 0, f"handoff_pass expected 0, got {rc}: {err}\n{out}")
        run_id = extract_run_id(err)
        require((repo / FIXTURE_FILE).read_bytes() == ROUND2, "Final edit should come from opencode round 2")
        require((evidence / "codex_editor.count").read_text(encoding="ascii") == "1", "Codex editor should run once")
        require((evidence / "opencode_editor.count").read_text(encoding="ascii") == "1", "OpenCode editor should run once")
        require((evidence / "claude_reviewer.count").read_text(encoding="ascii") == "2", "Claude reviewer should run twice")
        require("把 status 改成 round2 並保留換行" in (evidence / "opencode_editor_1.prompt").read_text(encoding="utf-8"),
                "Handoff instruction missing in opencode prompt")

        rec = load_record(repo, run_id)
        require(rec["status"] == "succeeded" and rec["round"] == 2 and rec["max_rounds"] == 3, f"Bad record: {rec}")
        require(len(rec["turns"]) == 4, f"Expected 4 turns, got {len(rec['turns'])}")
        require(rec["turns"][1]["handoff_to"] == "opencode", f"Missing handoff_to: {rec['turns'][1]}")
        require(rec["turns"][2]["agent"] == "opencode" and rec["turns"][2]["role"] == "edit", f"Bad turn 2: {rec['turns'][2]}")

        rc, st_out, st_err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo), "--run", run_id)
        require(rc == 0, f"status failed: {st_err}")
        for needle in ["round: 2 / 3", "1 review claude", "2 edit opencode", "HANDOFF: @opencode", "QA_M31_PASS"]:
            require(needle in st_out, f"status missing {needle!r}:\n{st_out}")


def check_handoff_limit(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m31-limit-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "scenario": "handoff_limit"}

        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--max-rounds", "2", "--timeout-ms", "8000",
            "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 1, f"handoff_limit expected exit 1, got {rc}: {err}")
        run_id = extract_run_id(err)
        require((evidence / "claude_reviewer.count").read_text(encoding="ascii") == "2", "Must stop at max_rounds=2")
        require((evidence / "opencode_editor.count").read_text(encoding="ascii") == "1", "Must not run round 3 editor")

        rec = load_record(repo, run_id)
        require(rec["status"] == "handoff_limit" and rec["round"] == 2, f"Bad limit record: {rec}")

        rc, st_out, st_err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo))
        require(rc == 0 and "status: handoff_limit" in st_out and "round: 2 / 2" in st_out, f"Bad status:\n{st_out}")


def check_team_send_followup(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m31-send-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "scenario": "round1_ok"}

        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--timeout-ms", "8000",
            "--task", TASK, "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 0, f"initial relay failed ({rc}): {err}")
        run_id = extract_run_id(err)

        cfg["scenario"] = "followup_edit"
        msg = "請將 status 改為 followup 並維持中文與 LF"
        rc, out, err = run_team(
            team, mock, cfg_path, cfg,
            "send", "--cwd", str(repo), "--run", run_id,
            "--editor", "opencode", "--reviewer", "agy",
            "--message", msg, "--timeout-ms", "8000",
        )
        require(rc == 0, f"team send failed ({rc}): {err}\n{out}")
        require((repo / FIXTURE_FILE).read_bytes() == FOLLOWUP, "Follow-up edit did not apply")
        require(msg in (evidence / "opencode_editor_1.prompt").read_text(encoding="utf-8"),
                "Follow-up message missing in editor prompt")

        rec = load_record(repo, run_id)
        require(rec["run_id"] == run_id and rec["round"] == 2 and rec["status"] == "succeeded", f"Bad followup record: {rec}")
        require(len(rec["turns"]) == 5, f"Expected 5 turns (2 + user + 2), got {len(rec['turns'])}")
        require(rec["turns"][2]["status"] == "user_followup" and rec["turns"][2]["message"] == msg, f"Bad user turn: {rec['turns'][2]}")
        require(rec["turns"][3]["agent"] == "opencode" and rec["turns"][4]["agent"] == "agy", f"Bad followup agents: {rec['turns'][3:]}")

        rc, st_out, st_err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo), "--run", run_id)
        require(rc == 0, f"status after send failed: {st_err}")
        for needle in [f"run_id: {run_id}", "status: succeeded", "editor: opencode", "reviewer: agy", "QA_M31_FOLLOWUP_OK"]:
            require(needle in st_out, f"status missing {needle!r}:\n{st_out}")


def check_edges_and_legacy(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m31-edge-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "scenario": "round1_ok"}

        for bad in ("0", "99", "abc"):
            rc, _, _ = run_team(team, mock, cfg_path, cfg, "relay", "--cwd", str(repo), "--max-rounds", bad, "--task", TASK, "--", FIXTURE_FILE.as_posix())
            require(rc == 2, f"relay --max-rounds {bad} expected 2, got {rc}")
            rc, _, _ = run_team(team, mock, cfg_path, cfg, "send", "--cwd", str(repo), "--max-rounds", bad, "--message", "hi")
            require(rc == 2, f"send --max-rounds {bad} expected 2, got {rc}")

        # Initial valid run
        rc, _, err = run_team(team, mock, cfg_path, cfg, "relay", "--cwd", str(repo), "--task", TASK, "--", FIXTURE_FILE.as_posix())
        require(rc == 0, f"setup relay failed: {err}")
        run_id = extract_run_id(err)

        # Reject empty --message
        rc, _, _ = run_team(team, mock, cfg_path, cfg, "send", "--cwd", str(repo), "--message", "")
        require(rc == 2, f"empty --message expected 2, got {rc}")

        # Reject send when HEAD changed
        (repo / "extra.txt").write_text("changed\n", encoding="utf-8")
        run_git(repo, "add", "extra.txt")
        run_git(repo, "-c", "user.name=QA", "-c", "user.email=qa@example.invalid",
                "-c", "commit.gpgsign=false", "-c", "core.hooksPath=.git/no-hooks",
                "commit", "--quiet", "-m", "move HEAD")
        rc, _, _ = run_team(team, mock, cfg_path, cfg, "send", "--cwd", str(repo), "--message", "should fail")
        require(rc != 0, f"send after HEAD changed must fail, got {rc}")

        # Legacy record without turns / max_rounds / round
        git_dir = Path(run_git(repo, "rev-parse", "--git-dir").decode("utf-8").strip())
        if not git_dir.is_absolute():
            git_dir = repo / git_dir
        legacy_id = "20261207T150000-000000002-000"
        head_sha = run_git(repo, "rev-parse", "HEAD").decode("ascii").strip()
        legacy = {
            "run_id": legacy_id,
            "status": "succeeded",
            "stage": "done",
            "editor": "codex",
            "reviewer": "claude",
            "head": head_sha,
            "task": TASK,
            "paths": [FIXTURE_FILE.as_posix()],
            "editor_session_id": "legacy-ed-1",
            "reviewer_session_id": "legacy-rv-2",
            "exit_code": 0,
            "retry_count": 0,
            "error": "",
            "review": "LEGACY_NO_TURNS_OK",
            "created_at": "2026-12-07T15:00:00Z",
            "updated_at": "2026-12-07T15:00:05Z",
        }
        (git_dir / "team" / "runs" / f"{legacy_id}.json").write_text(json.dumps(legacy), encoding="utf-8")
        rc, st_out, st_err = run_team(team, mock, cfg_path, cfg, "status", "--cwd", str(repo), "--run", legacy_id)
        require(rc == 0, f"legacy status failed ({rc}): {st_err}")
        for needle in [f"run_id: {legacy_id}", "legacy-ed-1", "legacy-rv-2", "LEGACY_NO_TURNS_OK"]:
            require(needle in st_out, f"legacy status missing {needle!r}:\n{st_out}")


def main():
    if "QA_M31_CONFIG" in os.environ:
        return provider_main()

    parser = argparse.ArgumentParser(description="Milestone 3-1 independent QA acceptance tests.")
    parser.add_argument("--team", required=True)
    parser.add_argument("--mock", required=True)
    args = parser.parse_args()

    tests = [
        ("handoff-to-opencode-pass", lambda: check_handoff_pass(args.team, args.mock)),
        ("handoff-limit-stops-safely", lambda: check_handoff_limit(args.team, args.mock)),
        ("team-send-followup-timeline", lambda: check_team_send_followup(args.team, args.mock)),
        ("edges-and-legacy-without-turns", lambda: check_edges_and_legacy(args.team, args.mock)),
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
