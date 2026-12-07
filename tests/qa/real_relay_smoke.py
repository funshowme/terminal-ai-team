"""Opt-in real-provider smoke test for a disposable relay fixture."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile

from relay_check import AFTER, BEFORE, FIXTURE_FILE, git_diff, init_repo, isolate_git_environment
from relay_check import snapshot


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--team", required=True, type=Path)
    parser.add_argument("--codex", required=True, type=Path)
    parser.add_argument("--claude", required=True, type=Path)
    parser.add_argument("--codex-model")
    parser.add_argument("--timeout-ms", default=90000, type=int)
    args = parser.parse_args()
    for executable in (args.team, args.codex, args.claude):
        if not executable.is_absolute() or not executable.is_file():
            parser.error("provide absolute paths to existing native executables")
    isolate_git_environment()
    with tempfile.TemporaryDirectory(prefix="terminal-ai-team-qa-") as directory:
        repo = Path(directory) / "中文 smoke repo"
        init_repo(repo, BEFORE)
        initial = snapshot(repo)
        expected = Path(directory) / "expected repo"
        init_repo(expected, BEFORE)
        (expected / FIXTURE_FILE).write_bytes(AFTER)
        env = dict(os.environ, TEAM_CODEX=str(args.codex), TEAM_CLAUDE=str(args.claude))
        for key in ("TEAM_CODEX_MODEL", "TEAM_CLAUDE_MODEL"):
            env.pop(key, None)
        if args.codex_model:
            env["TEAM_CODEX_MODEL"] = args.codex_model
        result = subprocess.run([
            str(args.team), "relay", "--cwd", str(repo), "--timeout-ms", str(args.timeout_ms),
            "--task", "Replace only 'status = draft' with 'status = ready' in the listed file. "
            "Preserve every other byte, including UTF-8 Chinese text and LF line endings.",
            "--", FIXTURE_FILE.as_posix(),
        ], cwd=directory, env=env, stdin=subprocess.DEVNULL, capture_output=True,
            timeout=4 * args.timeout_ms / 1000 + 10)
        stdout = result.stdout.decode("utf-8", errors="replace")
        stderr = result.stderr.decode("utf-8", errors="replace")
        phase = "Claude" if "team: starting Claude Code" in stderr else "Codex or preflight"
        print(f"Terminal exit {result.returncode}, last phase: {phase}")
        for marker in ("selected model", "TLS certificate", "authentication failed",
                       "usage or rate limit", "timed out", "did not report an empty tool list",
                       "did not return a successful JSON result"):
            if marker in stderr:
                print(f"Terminal reported: {marker}")
        if result.returncode != 0:
            return 1
        ids = re.findall(r"(?m)^(?:Codex|Claude Code) conversation: ([A-Za-z0-9_-]+)$", stdout)
        review = stdout.partition("Claude Code review:\n")[2].strip()
        if len(ids) != 2 or len(set(ids)) != 2 or not review:
            print("Missing distinct conversation IDs or nonempty review")
            return 1
        final = snapshot(repo)
        if any(final[key] != initial[key] for key in ("head", "refs", "index", "config")):
            print("Git metadata changed")
            return 1
        patch = git_diff(repo)
        if patch != git_diff(expected) or final["files"] != snapshot(expected)["files"]:
            print("Final patch or repository files differ from the expected edit")
            return 1
        print("Session IDs displayed: Codex [REDACTED], Claude Code [REDACTED]")
        print("Nonempty review displayed (text withheld)")
        print(f"Expected patch SHA-256: {hashlib.sha256(patch).hexdigest()}")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
