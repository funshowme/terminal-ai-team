"""Opt-in real-provider smoke test for Milestone 2-1: real Codex -> failing Claude stub -> status -> retry with real Claude."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile

from relay_check import AFTER, BEFORE, FIXTURE_FILE, git_diff, init_repo, isolate_git_environment
from relay_check import snapshot


def redact(text, *secrets):
    out = text
    for idx, s in enumerate(secrets, 1):
        if s:
            out = out.replace(s, f"[REDACTED_{idx}]")
    return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--team", required=True, type=Path)
    parser.add_argument("--codex", required=True, type=Path)
    parser.add_argument("--claude", required=True, type=Path)
    parser.add_argument("--fail-stub", required=True, type=Path)
    parser.add_argument("--codex-model", default="")
    parser.add_argument("--timeout-ms", default=120000, type=int)
    args = parser.parse_args()

    for exe in (args.team, args.codex, args.claude, args.fail_stub):
        if not exe.is_absolute() or not exe.is_file():
            parser.error(f"Missing executable: {exe}")

    isolate_git_environment()
    with tempfile.TemporaryDirectory(prefix="terminal-ai-team-m21-real-") as directory:
        repo = Path(directory) / "中文 retry smoke repo"
        init_repo(repo, BEFORE)
        initial = snapshot(repo)
        expected = Path(directory) / "expected repo"
        init_repo(expected, BEFORE)
        (expected / FIXTURE_FILE).write_bytes(AFTER)
        expected_patch = git_diff(expected)

        # Step 1: real Codex + failing Claude stub (auth failure -> exit 126)
        env1 = dict(os.environ, TEAM_CODEX=str(args.codex), TEAM_CLAUDE=str(args.fail_stub))
        for k in ("TEAM_CODEX_MODEL", "TEAM_CLAUDE_MODEL"):
            env1.pop(k, None)
        if args.codex_model:
            env1["TEAM_CODEX_MODEL"] = args.codex_model

        r1 = subprocess.run(
            [
                str(args.team), "relay", "--cwd", str(repo), "--timeout-ms", str(args.timeout_ms),
                "--task",
                "Replace only 'status = draft' with 'status = ready' in the listed file. "
                "Preserve every other byte, including UTF-8 Chinese text and LF line endings.",
                "--", FIXTURE_FILE.as_posix(),
            ],
            cwd=directory, env=env1, stdin=subprocess.DEVNULL, capture_output=True,
            timeout=args.timeout_ms / 1000 * 3 + 30,
        )
        err1 = r1.stderr.decode("utf-8", "replace")
        print(f"Step 1 (real Codex + fail stub Claude) exit={r1.returncode}")
        if r1.returncode != 126:
            print(f"Step 1 stderr:\n{err1}")
            return 1

        m_run = re.search(r"team: run ([0-9]+T[0-9]+-[0-9]+-[0-9]+)", err1)
        if not m_run:
            print("Missing run_id in Step 1 stderr")
            return 1
        run_id = m_run.group(1)

        # Verify patch after Codex edit
        patch1 = git_diff(repo)
        if patch1 != expected_patch:
            print("Step 1 Codex edit did not match expected patch")
            return 1

        # Step 2: team status --cwd REPO -> review_failed + codex_session_id
        st1 = subprocess.run(
            [str(args.team), "status", "--cwd", str(repo)],
            cwd=directory, env=env1, stdin=subprocess.DEVNULL, capture_output=True, timeout=20,
        )
        st1_out = st1.stdout.decode("utf-8", "replace")
        m_codex = re.search(r"(?m)^codex_session_id:\s*([A-Za-z0-9_-]+)$", st1_out)
        if st1.returncode != 0 or "status: review_failed" not in st1_out or not m_codex or "retryable: yes" not in st1_out:
            print(f"Step 2 status check failed (exit={st1.returncode}):\n{st1_out}")
            return 1
        codex_id = m_codex.group(1)
        print(f"Step 2 (status before retry): OK, run_id={run_id}, status=review_failed, codex_session_id=[REDACTED] (len={len(codex_id)})")

        # Step 3: team retry --cwd REPO with TEAM_CODEX pointing to non-existent path + real TEAM_CLAUDE
        env2 = dict(os.environ, TEAM_CODEX=str(Path(directory) / "codex-must-not-run.exe"), TEAM_CLAUDE=str(args.claude))
        for k in ("TEAM_CODEX_MODEL", "TEAM_CLAUDE_MODEL"):
            env2.pop(k, None)

        r2 = subprocess.run(
            [str(args.team), "retry", "--cwd", str(repo), "--timeout-ms", str(args.timeout_ms)],
            cwd=directory, env=env2, stdin=subprocess.DEVNULL, capture_output=True,
            timeout=args.timeout_ms / 1000 * 2 + 30,
        )
        out2 = r2.stdout.decode("utf-8", "replace")
        err2 = r2.stderr.decode("utf-8", "replace")
        print(f"Step 3 (retry with real Claude, Codex forbidden) exit={r2.returncode}")
        if r2.returncode != 0:
            print(f"Step 3 stderr:\n{err2}")
            return 1
        if "team: starting Codex" in err2:
            print("ERROR: retry attempted to start Codex!")
            return 1

        # Verify Codex edit still preserved and Git metadata unchanged
        final = snapshot(repo)
        if any(final[k] != initial[k] for k in ("head", "refs", "index", "config")):
            print("Git metadata changed during retry")
            return 1
        patch2 = git_diff(repo)
        if patch2 != expected_patch:
            print("Patch changed during retry")
            return 1

        # Step 4: team status --cwd REPO and --run ID -> succeeded, retry_count: 1, both IDs, review
        st2 = subprocess.run(
            [str(args.team), "status", "--cwd", str(repo), "--run", run_id],
            cwd=directory, env=env2, stdin=subprocess.DEVNULL, capture_output=True, timeout=20,
        )
        st2_out = st2.stdout.decode("utf-8", "replace")
        m_claude = re.search(r"(?m)^claude_session_id:\s*([A-Za-z0-9_-]+)$", st2_out)
        review = st2_out.partition("Claude Code review:\n")[2].strip()
        if (
            st2.returncode != 0
            or "status: succeeded" not in st2_out
            or "retry_count: 1" not in st2_out
            or f"codex_session_id: {codex_id}" not in st2_out
            or not m_claude
            or m_claude.group(1) == codex_id
            or not review
        ):
            print(f"Step 4 status --run check failed (exit={st2.returncode}):\n{redact(st2_out, codex_id)}")
            return 1

        claude_id = m_claude.group(1)
        print(f"Step 4 (status --run after retry): OK, status=succeeded, retry_count=1, codex_id=[REDACTED], claude_id=[REDACTED] (distinct), review_len={len(review)}")
        print(f"Expected patch SHA-256: {hashlib.sha256(patch2).hexdigest()}")
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
