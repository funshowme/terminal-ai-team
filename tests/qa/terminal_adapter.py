"""Native mock provider and adapter for the actual team relay command."""

import ctypes
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

from relay_check import AFTER, CASES, FIXTURE_FILE, REVIEW, SESSION, SURVIVE_SECONDS
from relay_check import require, snapshot

TASK = 'Set the fixture to ready; preserve "quotes", 中文 and LF.'
EXIT_CODES = {"ok": 0, "failed": 1, "timeout": 124, "not-logged-in": 126,
              "quota": 127, "cancelled": 130}
DIAGNOSTICS = {"failed": "did not return a successful JSON result",
               "timeout": "timed out", "cancelled": "cancelled",
               "not-logged-in": "authentication failed", "quota": "usage or rate limit"}


def emit(**fields):
    sys.stdout.buffer.write(json.dumps(fields).encode() + b"\n")
    sys.stdout.buffer.flush()


def provider(args):
    req = json.loads(Path(os.environ["QA_REQUEST"]).read_bytes())
    evidence, repo = Path(req["evidence"]), Path(req["repo"])
    stage = "claude" if args[0] == "-p" else "codex"
    target, status = CASES[req["case"]]
    if target != stage:
        status = "ok"
    prompt = sys.stdin.buffer.read()
    (evidence / f"{stage}.argv.json").write_text(json.dumps(args), encoding="ascii")
    if stage == "codex":
        require(Path.cwd().samefile(repo), "Codex received the wrong working directory")
        require(args == ["--ask-for-approval", "never", "exec", "--json", "--sandbox",
                         "workspace-write", "--model", "qa-codex-model", "-"],
                "Wrong Codex permissions, arguments or model")
        require(TASK.encode() in prompt and FIXTURE_FILE.as_posix().encode() in prompt,
                "Task or selected path changed before reaching Codex")
        emit(type="thread.started", thread_id=SESSION[stage])
    else:
        cwd = Path.cwd()
        require(not list(cwd.iterdir()) and not cwd.samefile(repo),
                "Review working directory is not separate and empty")
        (evidence / "claude.cwd").write_text(str(cwd), encoding="utf-8")
        require(args[:14] == ["-p", "--output-format", "stream-json", "--verbose", "--restricted",
                             "--tools", "", "--strict-mcp-config", "--mcp-config",
                             '{"mcpServers":{}}', "--disallowedTools", "mcp__*",
                             "--disable-slash-commands", "--settings"],
                "Wrong Claude tool or isolation flags")
        require(json.loads(args[14]) == {"disableAllHooks": True}
                and args[15] == "--system-prompt" and "Do not use tools" in args[16]
                and args[17:] == ["--model", "qa-claude-model"],
                "Wrong Claude hooks, prompt or model")
        header = f"Requested change (context):\n{TASK}\n\nSelected Git diff:\n".encode()
        require(prompt.startswith(header), "Task or diff envelope changed")
        (evidence / "claude.diff").write_bytes(prompt[len(header):])
        (evidence / "claude.before.json").write_text(json.dumps(snapshot(repo)), encoding="utf-8")
        emit(type="system", subtype="init", session_id=SESSION[stage], tools=[], mcp_servers=[])

    if status in ("timeout", "cancelled"):
        subprocess.Popen([sys.executable, "-B", __file__, "descendant", str(evidence), stage])
        deadline = time.monotonic() + 2
        while not (evidence / f"{stage}.descendant").exists():
            require(time.monotonic() < deadline, "Mock descendant did not start")
            time.sleep(0.01)
    (evidence / f"{stage}.ready").write_text(str(time.time()), encoding="ascii")
    if status in ("timeout", "cancelled"):
        time.sleep(SURVIVE_SECONDS)
        (evidence / f"{stage}.survived").touch()
        return 19
    if status in ("not-logged-in", "quota"):
        print({"not-logged-in": "Not logged in", "quota": "Usage limit reached"}[status],
              file=sys.stderr)
        return 7
    if status == "failed":
        emit(type="turn.failed", error={"message": "QA fixture rejected"})
        return 7
    if stage == "codex":
        (repo / FIXTURE_FILE).write_bytes(AFTER)
        emit(type="turn.completed")
    else:
        emit(type="result", subtype="success", is_error=False, session_id=SESSION[stage],
             result=REVIEW)
    return 0


def descendant(evidence, stage):
    (evidence / f"{stage}.descendant").touch()
    time.sleep(SURVIVE_SECONDS + 0.1)
    (evidence / f"{stage}.survived").touch()
    return 0


def adapter(team, codex, claude, manifest):
    request = json.loads(manifest.read_bytes())
    evidence = Path(request["evidence"])
    target, outcome = CASES[request["case"]]
    windows = os.name == "nt"
    if windows and outcome == "cancelled":
        console = ctypes.windll.kernel32
        if not console.GetConsoleCP():
            require(console.AllocConsole(), "Could not allocate a console for CTRL_BREAK_EVENT")
        require(console.GetConsoleCP(), "No Windows console for the interrupt test")

    env = dict(os.environ, TEAM_CODEX=codex, TEAM_CLAUDE=claude,
               TEAM_CODEX_MODEL="qa-codex-model", TEAM_CLAUDE_MODEL="qa-claude-model",
               QA_PYTHON=sys.executable, QA_SCRIPT=__file__, QA_REQUEST=str(manifest))
    timeout = request["timeout_ms"] if outcome == "timeout" else 8000
    args = [team, "relay", "--cwd", request["repo"], "--timeout-ms", str(timeout),
            "--task", TASK, "--", FIXTURE_FILE.as_posix()]
    flags = subprocess.CREATE_NEW_PROCESS_GROUP if windows else 0
    with subprocess.Popen(args, env=env, creationflags=flags, stdin=subprocess.DEVNULL,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as terminal:
        try:
            if outcome == "cancelled":
                marker = Path(request["cancel_request"])
                deadline = time.monotonic() + 10
                while not marker.exists():
                    require(terminal.poll() is None, "Terminal exited before the cancellation event")
                    require(time.monotonic() < deadline, "No cancellation request was delivered")
                    time.sleep(0.01)
                terminal.send_signal(signal.CTRL_BREAK_EVENT if windows else signal.SIGINT)
            stdout, stderr = terminal.communicate(timeout=18)
        finally:
            if terminal.poll() is None:
                terminal.kill()
                terminal.wait()
    sys.stdout.buffer.write(stdout)
    sys.stderr.buffer.write(stderr)
    diagnostic_text = stderr.decode("utf-8", errors="replace")
    stage = "claude" if "team: starting Claude Code" in diagnostic_text else "codex"
    require(terminal.returncode == EXIT_CODES[outcome],
            f"Expected Terminal exit {EXIT_CODES[outcome]}, got {terminal.returncode}: "
            f"{' | '.join(diagnostic_text.splitlines())}")
    require(stage == target, f"Terminal entered stage {stage}, expected {target}")
    if outcome in ("timeout", "cancelled"):
        require((evidence / f"{stage}.descendant").exists(), "The tested child had no descendant")
    cwd_file = evidence / "claude.cwd"
    if cwd_file.exists():
        require(not Path(cwd_file.read_text(encoding="utf-8")).exists(),
                "Terminal left behind the Claude review directory")
    if outcome != "ok":
        diagnostic = next((line for line in diagnostic_text.splitlines()
                           if DIAGNOSTICS[outcome] in line), "")
        require(diagnostic, "Terminal did not display the expected diagnostic")
    else:
        diagnostic = ""
    normalized = {"stage": stage, "status": outcome, "terminal_ok": terminal.returncode == 0,
                  "diagnostic": diagnostic, "terminal_exit": terminal.returncode}
    (evidence / "result.json").write_text(json.dumps(normalized), encoding="utf-8")
    return 0


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "descendant":
        raise SystemExit(descendant(Path(sys.argv[2]), sys.argv[3]))
    if "QA_ARGC" in os.environ:
        args = [os.environ[f"QA_ARG_{i}"][1:] for i in range(1, int(os.environ["QA_ARGC"]))]
        raise SystemExit(provider(args))
    if "QA_REQUEST" in os.environ:
        raise SystemExit(provider(sys.argv[1:]))
    if len(sys.argv) == 4:
        raise SystemExit(adapter(sys.argv[1], sys.argv[2], sys.argv[2], Path(sys.argv[3])))
    if len(sys.argv) == 5:
        raise SystemExit(adapter(*sys.argv[1:4], Path(sys.argv[4])))
    raise SystemExit("expected TEAM CODEX_MOCK [CLAUDE_MOCK] request.json")
