"""Independent QA acceptance suite for Milestone 3-2: team ui (split-pane interactive workbench)."""

import argparse
import json
import os
from pathlib import Path
import re
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time

if os.name != "nt":
    import fcntl
    import pty
    import select
    import termios

FIXTURE_FILE = Path("資料") / "工作台 樣本.txt"
BEFORE = "title = 工作台測資\nstatus = draft\nnote = 保留這一行\n".encode("utf-8")
EDIT1 = "title = 工作台測資\nstatus = edited1\nnote = 保留這一行\n".encode("utf-8")
EDIT2 = "title = 工作台測資\nstatus = followup2\nnote = 保留這一行\n".encode("utf-8")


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
    repo = base_dir / "工作台 測試" / "中文 路徑"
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
    cfg = json.loads(Path(os.environ["QA_M32_CONFIG"]).read_bytes())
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

    _ = sys.stdin.buffer.read()
    mode = cfg.get("modes", {}).get(f"{agent}:{role}", "ok")
    if mode == "quota_first" and count == 1:
        print("Usage limit reached", file=sys.stderr)
        return 7

    sid = f"qa-m32-{agent}-{role}-{count}"
    if role == "editor":
        (repo / FIXTURE_FILE).write_bytes(EDIT2 if agent == "opencode" else EDIT1)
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

    if mode == "long_review":
        review = "\n".join(f"QA_M32_LINE_{i:02d}：審查細節說明" for i in range(1, 55))
    else:
        review = f"QA_M32_REVIEW_{agent}_{count}：審查完成"

    if agent == "claude":
        emit(type="system", subtype="init", session_id=sid, tools=[], mcp_servers=[])
        emit(type="result", subtype="success", is_error=False, session_id=sid, result=review)
    elif agent == "opencode":
        emit(type="step_start", sessionID=sid)
        emit(type="text", sessionID=sid, part={"text": review})
        emit(type="step_finish", sessionID=sid, part={"reason": "stop"})
    elif agent == "agy":
        emit(type="system", subtype="init", session_id=sid)
        emit(type="result", subtype="success", is_error=False, session_id=sid, result=review)
    else:
        emit(type="thread.started", thread_id=sid)
        emit(type="item.completed", item={"type": "agent_message", "text": review})
        emit(type="turn.completed")
    return 0


def make_env(mock, cfg_path):
    env = dict(
        os.environ,
        TEAM_CODEX=str(mock),
        TEAM_CLAUDE=str(mock),
        TEAM_AGY=str(mock),
        TEAM_OPENCODE=str(mock),
        QA_PYTHON=sys.executable,
        QA_SCRIPT=str(Path(__file__).resolve()),
        QA_M32_CONFIG=str(cfg_path),
    )
    for k in ("TEAM_CODEX_MODEL", "TEAM_CLAUDE_MODEL", "TEAM_AGY_MODEL", "TEAM_OPENCODE_MODEL"):
        env.pop(k, None)
    return env


def run_team(team, mock, cfg_path, cfg, *args):
    cfg_path.write_text(json.dumps(cfg), encoding="utf-8")
    proc = subprocess.run(
        [str(team), *args],
        env=make_env(mock, cfg_path),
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


def assert_clean_git_status(repo):
    porcelain = run_git(repo, "status", "--porcelain=v1").decode("utf-8", "replace")
    require("team" not in porcelain and ".json" not in porcelain, f"git status polluted: {porcelain!r}")


def check_empty_non_tty_and_invalid(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m32-empty-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {}}

        # Non-TTY pipe: by design outputs single plain-text frame (0 ANSI ESC) and exits 0 without blocking
        rc, out, err = run_team(team, mock, cfg_path, cfg, "ui", "--cwd", str(repo))
        require(rc == 0, f"non-TTY empty ui expected 0, got {rc}: {err}")
        require("\x1b" not in out, "non-TTY frame must not emit ANSI escape sequences")
        for needle in ["Terminal AI Team", "Runs: 0", "No runs yet. Press [n] to start a task.", "[q] Quit"]:
            require(needle in out, f"empty ui missing {needle!r}:\n{out}")
        require(not (repo / ".git" / "team").exists(), "empty ui must not create .git/team")

        # Invalid arguments
        for bad in (["--width", "59"], ["--width", "301"], ["--height", "13"], ["--height", "121"]):
            rc, _, _ = run_team(team, mock, cfg_path, cfg, "ui", "--cwd", str(repo), *bad)
            require(rc == 2, f"ui {bad} expected 2, got {rc}")
        rc, _, _ = run_team(team, mock, cfg_path, cfg, "ui", "--render-once")
        require(rc == 2, f"ui without --cwd expected 2, got {rc}")
        rc, _, _ = run_team(team, mock, cfg_path, cfg, "ui", "--cwd", str(repo), "--run", "20990101T000000-000000000-999")
        require(rc == 1, f"ui unknown --run expected 1, got {rc}")


def check_unicode_timeline_and_store(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m32-render-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {"claude:reviewer": "quota_first"}}

        rc, _, err = run_team(
            team, mock, cfg_path, cfg,
            "relay", "--cwd", str(repo), "--task", "更新中文測資", "--", FIXTURE_FILE.as_posix(),
        )
        require(rc == 127, f"expected 127, got {rc}: {err}")
        run_id = re.search(r"team: run ([0-9]+T[0-9]+-[0-9]+-[0-9]+)", err).group(1)

        rc, _, err = run_team(team, mock, cfg_path, cfg, "retry", "--cwd", str(repo), "--reviewer", "opencode")
        require(rc == 0, f"retry failed ({rc}): {err}")

        rc, _, err = run_team(team, mock, cfg_path, cfg, "send", "--cwd", str(repo), "--message", "補充中文說明")
        require(rc == 0, f"send failed ({rc}): {err}")
        assert_clean_git_status(repo)

        rc, out, err = run_team(team, mock, cfg_path, cfg, "ui", "--cwd", str(repo), "--run", run_id, "--render-once", "--width", "100", "--height", "42")
        require(rc == 0, f"ui render-once failed ({rc}): {err}")
        require("\x1b" not in out, "render-once must not emit ANSI escapes")
        for needle in ["Runs: 1", run_id, "codex->opencode", "補充中文說明", "QA_M32_REVIEW_opencode"]:
            require(needle in out, f"ui render missing {needle!r}:\n{out}")


# --- POSIX PTY interactive tests ---

class PtySession:
    def __init__(self, args, env, cols=100, rows=28):
        self.master, self.slave = pty.openpty()
        winsize = struct.pack("HHHH", rows, cols, 0, 0)
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, winsize)
        self.orig_termios = termios.tcgetattr(self.slave)
        self.proc = subprocess.Popen(
            args,
            env=env,
            stdin=self.slave,
            stdout=self.slave,
            stderr=self.slave,
            close_fds=True,
        )
        self.buf = bytearray()

    def read_until(self, needle, timeout=8.0):
        deadline = time.monotonic() + timeout
        needle_bytes = needle.encode("utf-8") if isinstance(needle, str) else needle
        while time.monotonic() < deadline:
            if needle_bytes in self.buf:
                return self.buf.decode("utf-8", "replace")
            r, _, _ = select.select([self.master], [], [], 0.05)
            if r:
                try:
                    chunk = os.read(self.master, 4096)
                    if not chunk:
                        break
                    self.buf.extend(chunk)
                except OSError:
                    break
            elif self.proc.poll() is not None:
                break
        return self.buf.decode("utf-8", "replace")

    def drain(self, duration=0.25):
        deadline = time.monotonic() + duration
        while time.monotonic() < deadline:
            r, _, _ = select.select([self.master], [], [], 0.05)
            if r:
                try:
                    chunk = os.read(self.master, 4096)
                    if not chunk:
                        break
                    self.buf.extend(chunk)
                except OSError:
                    break

    def send(self, data):
        os.write(self.master, data.encode("utf-8") if isinstance(data, str) else data)

    def wait_exit(self, timeout=8.0):
        rc = self.proc.wait(timeout=timeout)
        self.drain(0.2)
        after_termios = termios.tcgetattr(self.slave)
        text = self.buf.decode("utf-8", "replace")
        os.close(self.master)
        os.close(self.slave)
        return rc, text, self.orig_termios, after_termios


def assert_termios_restored(before, after, output):
    require("\x1b[?1049l" in output and "\x1b[?25h" in output, "Missing terminal restore ANSI sequence")
    # Compare lflag/iflag/oflag
    require(before[0] == after[0] and before[1] == after[1] and before[3] == after[3],
            f"termios not restored: before={(before[0], before[1], before[3])} after={(after[0], after[1], after[3])}")


def check_posix_pty_nav_scroll_reload_quit(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m32-pty-nav-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {"claude:reviewer": "long_review"}}

        rc, _, err = run_team(team, mock, cfg_path, cfg, "relay", "--cwd", str(repo), "--task", "第一筆長審查任務", "--", FIXTURE_FILE.as_posix())
        require(rc == 0, f"run 1 failed: {err}")
        run1 = re.search(r"team: run ([0-9]+T[0-9]+-[0-9]+-[0-9]+)", err).group(1)

        run_git(repo, "checkout", "--", ".")
        cfg["modes"] = {}
        rc, _, err = run_team(team, mock, cfg_path, cfg, "relay", "--cwd", str(repo), "--task", "第二筆任務", "--", FIXTURE_FILE.as_posix())
        require(rc == 0, f"run 2 failed: {err}")
        run2 = re.search(r"team: run ([0-9]+T[0-9]+-[0-9]+-[0-9]+)", err).group(1)

        sess = PtySession([str(team), "ui", "--cwd", str(repo)], make_env(mock, cfg_path), cols=100, rows=28)
        out = sess.read_until("Runs: 2")
        require("\x1b[?1049h" in out and run2 in out, "Initial PTY frame missing alt-screen or newest run")

        # Navigate down with arrow key to run1, verify long review top appears
        sess.buf.clear()
        sess.send("\x1b[B")
        out = sess.read_until("QA_M32_LINE_01")
        require(run1 in out and "QA_M32_LINE_01" in out, "Down arrow did not select run 1")

        # Scroll down right pane with 'd' twice to reach later lines
        sess.buf.clear()
        sess.send("d")
        sess.drain(0.2)
        sess.send("d")
        out = sess.read_until("QA_M32_LINE_45")
        require("QA_M32_LINE_45" in out, "Right pane scroll down ('d') did not reveal later lines")

        # Scroll up with 'u' and switch back with 'k' and 'j' and Up arrow
        sess.send("u")
        sess.drain(0.15)
        sess.send("k")
        out = sess.read_until(run2)
        require(run2 in out, "'k' did not navigate back to run 2")
        sess.send("j")
        sess.drain(0.15)
        sess.send("\x1b[A")
        sess.drain(0.15)

        # External 3rd run + 'R' reload
        run_git(repo, "checkout", "--", ".")
        rc, _, err = run_team(team, mock, cfg_path, cfg, "relay", "--cwd", str(repo), "--task", "第三筆外部任務", "--", FIXTURE_FILE.as_posix())
        require(rc == 0, f"run 3 failed: {err}")
        sess.buf.clear()
        sess.send("R")
        out = sess.read_until("Runs: 3")
        require("Runs: 3" in out, "'R' reload did not pick up 3rd run")

        sess.send("q")
        rc, out, before, after = sess.wait_exit()
        require(rc == 0, f"q exit expected 0, got {rc}")
        assert_termios_restored(before, after, out)

        # Also verify Esc exit
        sess2 = PtySession([str(team), "ui", "--cwd", str(repo)], make_env(mock, cfg_path), cols=100, rows=28)
        sess2.read_until("Runs: 3")
        sess2.send("\x1b")
        rc, out, before, after = sess2.wait_exit()
        require(rc == 0, f"Esc exit expected 0, got {rc}")
        assert_termios_restored(before, after, out)


def check_posix_pty_narrow_and_signals(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m32-pty-sig-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {}}
        cfg_path.write_text(json.dumps(cfg), encoding="utf-8")

        # Narrow window protection (50x12 < 60x14)
        sess = PtySession([str(team), "ui", "--cwd", str(repo)], make_env(mock, cfg_path), cols=50, rows=12)
        out = sess.read_until("Resize to at least 60x14")
        require("Resize to at least 60x14" in out, f"Narrow window guard missing: {out!r}")
        sess.send("q")
        rc, out, before, after = sess.wait_exit()
        require(rc == 0, f"Narrow window q exit expected 0, got {rc}")
        assert_termios_restored(before, after, out)

        # SIGINT and SIGTERM clean restore
        for sig in (signal.SIGINT, signal.SIGTERM):
            sess = PtySession([str(team), "ui", "--cwd", str(repo)], make_env(mock, cfg_path), cols=100, rows=28)
            sess.read_until("Runs: 0")
            sess.proc.send_signal(sig)
            rc, out, before, after = sess.wait_exit()
            require(rc == 130, f"{sig.name} exit expected 130, got {rc}")
            assert_termios_restored(before, after, out)


def check_posix_pty_interactive_actions(team, mock):
    with tempfile.TemporaryDirectory(prefix="qa-m32-pty-act-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {"claude:reviewer": "quota_first"}}
        cfg_path.write_text(json.dumps(cfg), encoding="utf-8")

        sess = PtySession([str(team), "ui", "--cwd", str(repo)], make_env(mock, cfg_path), cols=100, rows=28)
        sess.read_until("Runs: 0")

        # 1) Press 'n' -> new task (codex edit + claude quota fail 127)
        sess.buf.clear()
        sess.send("n")
        sess.read_until("Task: ")
        sess.send("互動新建中文任務\n")
        sess.read_until("Paths")
        sess.send(f'"{FIXTURE_FILE.as_posix()}"\n')
        sess.read_until("Editor")
        sess.send("codex\n")
        sess.read_until("Reviewer")
        sess.send("claude\n")
        sess.read_until("Max rounds")
        sess.send("1\n")
        out = sess.read_until("Press Enter to return.", timeout=15.0)
        require("Action exit: 127" in out, f"Expected Action exit: 127:\n{out}")
        sess.buf.clear()
        sess.send("\n")
        out = sess.read_until("Runs: 1")
        require("Runs: 1" in out, "Did not return to UI with Runs: 1")
        assert_clean_git_status(repo)

        latest_id = (repo / ".git" / "team" / "latest").read_text(encoding="ascii").strip()
        rec = json.loads((repo / ".git" / "team" / "runs" / f"{latest_id}.json").read_text(encoding="utf-8"))
        require(rec["status"] == "review_failed", f"Expected review_failed, got {rec}")

        # 2) Press 'r' -> retry switching reviewer to opencode
        sess.buf.clear()
        sess.send("r")
        sess.read_until("Reviewer")
        sess.send("opencode\n")
        out = sess.read_until("Press Enter to return.", timeout=15.0)
        require("Action exit: 0" in out, f"Expected retry Action exit: 0:\n{out}")
        sess.buf.clear()
        sess.send("\n")
        sess.read_until("Runs: 1")
        require((evidence / "codex_editor.count").read_text(encoding="ascii") == "1", "Retry must not re-run codex editor")
        rec = json.loads((repo / ".git" / "team" / "runs" / f"{latest_id}.json").read_text(encoding="utf-8"))
        require(rec["status"] == "succeeded" and rec["retry_count"] == 1 and rec["reviewer"] == "opencode", f"Bad retry rec: {rec}")

        # 3) Press 's' -> send follow-up (opencode edit + claude review)
        sess.buf.clear()
        sess.send("s")
        sess.read_until("Message: ")
        sess.send("工作台補充指示\n")
        sess.read_until("Editor")
        sess.send("opencode\n")
        sess.read_until("Reviewer")
        sess.send("claude\n")
        out = sess.read_until("Press Enter to return.", timeout=15.0)
        require("Action exit: 0" in out, f"Expected send Action exit: 0:\n{out}")
        sess.buf.clear()
        sess.send("\n")
        sess.read_until("Runs: 1")
        assert_clean_git_status(repo)
        rec = json.loads((repo / ".git" / "team" / "runs" / f"{latest_id}.json").read_text(encoding="utf-8"))
        require(rec["status"] == "succeeded" and rec["round"] == 2 and any(t.get("status") == "user_followup" for t in rec["turns"]), f"Bad send rec: {rec}")

        sess.send("q")
        rc, out, before, after = sess.wait_exit()
        require(rc == 0, f"Final q exit expected 0, got {rc}")
        assert_termios_restored(before, after, out)


# --- Windows ConPTY interactive test ---

def check_windows_conpty_interactive_actions(team, mock):
    import ctypes
    from ctypes import wintypes

    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

    class COORD(ctypes.Structure):
        _fields_ = [("X", ctypes.c_short), ("Y", ctypes.c_short)]

    class STARTUPINFOEXW(ctypes.Structure):
        _fields_ = [
            ("cb", wintypes.DWORD),
            ("lpReserved", wintypes.LPWSTR),
            ("lpDesktop", wintypes.LPWSTR),
            ("lpTitle", wintypes.LPWSTR),
            ("dwX", wintypes.DWORD),
            ("dwY", wintypes.DWORD),
            ("dwXSize", wintypes.DWORD),
            ("dwYSize", wintypes.DWORD),
            ("dwXCountChars", wintypes.DWORD),
            ("dwYCountChars", wintypes.DWORD),
            ("dwFillAttribute", wintypes.DWORD),
            ("dwFlags", wintypes.DWORD),
            ("wShowWindow", wintypes.WORD),
            ("cbReserved2", wintypes.WORD),
            ("lpReserved2", ctypes.c_void_p),
            ("hStdInput", wintypes.HANDLE),
            ("hStdOutput", wintypes.HANDLE),
            ("hStdError", wintypes.HANDLE),
            ("lpAttributeList", ctypes.c_void_p),
        ]

    class PROCESS_INFORMATION(ctypes.Structure):
        _fields_ = [
            ("hProcess", wintypes.HANDLE),
            ("hThread", wintypes.HANDLE),
            ("dwProcessId", wintypes.DWORD),
            ("dwThreadId", wintypes.DWORD),
        ]

    EXTENDED_STARTUPINFO_PRESENT = 0x00080000
    CREATE_UNICODE_ENVIRONMENT = 0x00000400
    PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE = 0x00020016

    kernel32.CreatePipe.argtypes = [ctypes.POINTER(wintypes.HANDLE), ctypes.POINTER(wintypes.HANDLE), ctypes.c_void_p, wintypes.DWORD]
    kernel32.CreatePseudoConsole.argtypes = [COORD, wintypes.HANDLE, wintypes.HANDLE, wintypes.DWORD, ctypes.POINTER(wintypes.HANDLE)]
    kernel32.ClosePseudoConsole.argtypes = [wintypes.HANDLE]
    kernel32.InitializeProcThreadAttributeList.argtypes = [ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.POINTER(ctypes.c_size_t)]
    kernel32.UpdateProcThreadAttribute.argtypes = [ctypes.c_void_p, wintypes.DWORD, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p]
    kernel32.DeleteProcThreadAttributeList.argtypes = [ctypes.c_void_p]
    kernel32.CreateProcessW.argtypes = [wintypes.LPCWSTR, wintypes.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.BOOL, wintypes.DWORD, ctypes.c_void_p, wintypes.LPCWSTR, ctypes.c_void_p, ctypes.POINTER(PROCESS_INFORMATION)]
    kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
    kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    kernel32.ReadFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    kernel32.WriteFile.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p]
    kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

    with tempfile.TemporaryDirectory(prefix="qa-m32-win-conpty-") as tmp:
        root = Path(tmp)
        repo = init_unicode_repo(root)
        evidence = root / "evidence"
        evidence.mkdir()
        cfg_path = root / "cfg.json"
        cfg = {"repo": str(repo), "evidence": str(evidence), "modes": {"claude:reviewer": "quota_first"}}
        cfg_path.write_text(json.dumps(cfg), encoding="utf-8")

        in_r, in_w = wintypes.HANDLE(), wintypes.HANDLE()
        out_r, out_w = wintypes.HANDLE(), wintypes.HANDLE()
        require(kernel32.CreatePipe(ctypes.byref(in_r), ctypes.byref(in_w), None, 0), "CreatePipe in failed")
        require(kernel32.CreatePipe(ctypes.byref(out_r), ctypes.byref(out_w), None, 0), "CreatePipe out failed")

        hpc = wintypes.HANDLE()
        hr = kernel32.CreatePseudoConsole(COORD(100, 28), in_r, out_w, 0, ctypes.byref(hpc))
        require(hr == 0, f"CreatePseudoConsole failed: {hr}")

        attr_size = ctypes.c_size_t(0)
        kernel32.InitializeProcThreadAttributeList(None, 1, 0, ctypes.byref(attr_size))
        attr_buf = ctypes.create_string_buffer(attr_size.value)
        require(kernel32.InitializeProcThreadAttributeList(attr_buf, 1, 0, ctypes.byref(attr_size)), "InitAttr failed")
        require(kernel32.UpdateProcThreadAttribute(attr_buf, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, hpc, ctypes.sizeof(hpc), None, None), "UpdateAttr failed")

        si = STARTUPINFOEXW()
        si.cb = ctypes.sizeof(STARTUPINFOEXW)
        si.dwFlags = 0x00000100  # STARTF_USESTDHANDLES with NULL handles -> attach to ConPTY
        si.lpAttributeList = ctypes.addressof(attr_buf)
        pi = PROCESS_INFORMATION()

        env = make_env(mock, cfg_path)
        env_block = "\0".join(f"{k}={v}" for k, v in env.items()) + "\0\0"
        env_buf = ctypes.create_unicode_buffer(env_block)
        cmdline = f'"{team}" ui --cwd "{repo}"'
        cmd_buf = ctypes.create_unicode_buffer(cmdline)

        ok = kernel32.CreateProcessW(
            None, cmd_buf, None, None, False,
            EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
            env_buf, str(root), ctypes.byref(si), ctypes.byref(pi),
        )
        require(ok, f"CreateProcessW failed: {ctypes.get_last_error()}")

        kernel32.CloseHandle(in_r)
        kernel32.CloseHandle(out_w)

        buf = bytearray()
        lock = threading.Lock()
        stop_evt = threading.Event()

        def reader():
            raw = ctypes.create_string_buffer(4096)
            read_n = wintypes.DWORD(0)
            while not stop_evt.is_set():
                if not kernel32.ReadFile(out_r, raw, 4096, ctypes.byref(read_n), None) or read_n.value == 0:
                    break
                with lock:
                    buf.extend(raw.raw[:read_n.value])

        t = threading.Thread(target=reader, daemon=True)
        t.start()

        def wait_for(needle, timeout=15.0):
            deadline = time.monotonic() + timeout
            nb = needle.encode("utf-8")
            while time.monotonic() < deadline:
                with lock:
                    if nb in buf:
                        return buf.decode("utf-8", "replace")
                time.sleep(0.05)
            with lock:
                return buf.decode("utf-8", "replace")

        def send(text):
            data = text.encode("utf-8")
            written = wintypes.DWORD(0)
            kernel32.WriteFile(in_w, data, len(data), ctypes.byref(written), None)

        try:
            out = wait_for("Runs: 0", timeout=10.0)
            require("Runs: 0" in out, f"ConPTY did not render Runs: 0:\n{out}")

            # 1) New task 'n' -> codex edit + claude quota fail 127
            with lock:
                buf.clear()
            send("n")
            require("Task:" in wait_for("Task:"), "Missing Task prompt")
            send("Windows互動新建\r\n")
            require("Paths" in wait_for("Paths"), "Missing Paths prompt")
            send(f'"{FIXTURE_FILE.as_posix()}"\r\n')
            require("Editor" in wait_for("Editor"), "Missing Editor prompt")
            send("codex\r\n")
            require("Reviewer" in wait_for("Reviewer"), "Missing Reviewer prompt")
            send("claude\r\n")
            require("Max rounds" in wait_for("Max rounds"), "Missing Max rounds prompt")
            send("1\r\n")
            out = wait_for("Press Enter to return.", timeout=20.0)
            require("Action exit: 127" in out, f"Win ConPTY new task expected 127:\n{out}")
            with lock:
                buf.clear()
            send("\r\n")
            require("Runs: 1" in wait_for("Runs: 1", timeout=10.0), "Win ConPTY did not return to UI")
            assert_clean_git_status(repo)

            latest_id = (repo / ".git" / "team" / "latest").read_text(encoding="ascii").strip()
            rec = json.loads((repo / ".git" / "team" / "runs" / f"{latest_id}.json").read_text(encoding="utf-8"))
            require(rec["status"] == "review_failed", f"Expected review_failed, got {rec}")

            # 2) Retry 'r' -> switch to opencode
            with lock:
                buf.clear()
            send("r")
            require("Reviewer" in wait_for("Reviewer [keep]:"), "Missing retry Reviewer prompt")
            with lock:
                buf.clear()
            send("opencode\r\n")
            out = wait_for("Press Enter to return.", timeout=20.0)
            require("Action exit: 0" in out, f"Win ConPTY retry expected 0:\n{out}")
            with lock:
                buf.clear()
            send("\r\n")
            require("Runs: 1" in wait_for("Runs: 1", timeout=10.0), "Win ConPTY did not return after retry")
            require((evidence / "codex_editor.count").read_text(encoding="ascii") == "1", "Retry must not re-run codex")
            rec = json.loads((repo / ".git" / "team" / "runs" / f"{latest_id}.json").read_text(encoding="utf-8"))
            require(rec["status"] == "succeeded" and rec["retry_count"] == 1 and rec["reviewer"] == "opencode", f"Bad retry rec: {rec}")

            # 3) Send follow-up 's' -> opencode edit + claude review
            with lock:
                buf.clear()
            send("s")
            require("Message:" in wait_for("Message:"), "Missing Message prompt")
            send("Windows工作台補充\r\n")
            require("Editor" in wait_for("Editor [keep]:"), "Missing send Editor prompt")
            send("opencode\r\n")
            require("Reviewer" in wait_for("Reviewer [keep]:"), "Missing send Reviewer prompt")
            with lock:
                buf.clear()
            send("claude\r\n")
            out = wait_for("Press Enter to return.", timeout=20.0)
            require("Action exit: 0" in out, f"Win ConPTY send expected 0:\n{out}")
            with lock:
                buf.clear()
            send("\r\n")
            require("Runs: 1" in wait_for("Runs: 1", timeout=10.0), "Win ConPTY did not return after send")
            assert_clean_git_status(repo)
            rec = json.loads((repo / ".git" / "team" / "runs" / f"{latest_id}.json").read_text(encoding="utf-8"))
            require(rec["status"] == "succeeded" and rec["round"] == 2 and any(t.get("status") == "user_followup" for t in rec["turns"]), f"Bad send rec: {rec}")

            # 4) Quit 'q'
            send("q")
            wait_res = kernel32.WaitForSingleObject(pi.hProcess, 10000)
            require(wait_res == 0, "Win ConPTY team ui did not exit after q")
            exit_code = wintypes.DWORD(99)
            kernel32.GetExitCodeProcess(pi.hProcess, ctypes.byref(exit_code))
            require(exit_code.value == 0, f"Win ConPTY exit expected 0, got {exit_code.value}")
        finally:
            stop_evt.set()
            kernel32.ClosePseudoConsole(hpc)
            kernel32.CloseHandle(in_w)
            kernel32.CloseHandle(out_r)
            kernel32.CloseHandle(pi.hThread)
            kernel32.CloseHandle(pi.hProcess)
            kernel32.DeleteProcThreadAttributeList(attr_buf)


def main():
    if "QA_M32_CONFIG" in os.environ:
        return provider_main()

    parser = argparse.ArgumentParser(description="Milestone 3-2 independent QA acceptance tests for team ui.")
    parser.add_argument("--team", required=True)
    parser.add_argument("--mock", required=True)
    args = parser.parse_args()

    tests = [
        ("empty-non-tty-and-invalid-args", lambda: check_empty_non_tty_and_invalid(args.team, args.mock)),
        ("unicode-path-timeline-and-clean-git", lambda: check_unicode_timeline_and_store(args.team, args.mock)),
    ]
    if os.name == "nt":
        tests.append(("windows-conpty-interactive-new-retry-send", lambda: check_windows_conpty_interactive_actions(args.team, args.mock)))
    else:
        tests.append(("posix-pty-nav-scroll-reload-quit-esc", lambda: check_posix_pty_nav_scroll_reload_quit(args.team, args.mock)))
        tests.append(("posix-pty-narrow-guard-and-signals", lambda: check_posix_pty_narrow_and_signals(args.team, args.mock)))
        tests.append(("posix-pty-interactive-new-retry-send", lambda: check_posix_pty_interactive_actions(args.team, args.mock)))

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
