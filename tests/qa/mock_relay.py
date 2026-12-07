"""Offline synthetic providers and a reference adapter for harness self-tests."""

import json
from pathlib import Path
import subprocess
import sys
import time

from relay_check import AFTER, CASES, FIXTURE_FILE, REVIEW, SESSION, SURVIVE_SECONDS
from relay_check import git_diff, snapshot

DIAGNOSTICS = {
    "failed": "Provider exited with an error.",
    "not-logged-in": "Provider is not logged in.",
    "quota": "Provider quota exhausted.",
    "timeout": "Provider timed out.",
    "cancelled": "Provider was cancelled.",
}


def emit_document(path, value):
    path.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")


def provider(request, stage, outcome, fault):
    repo = Path.cwd()
    evidence = Path(request["evidence"])
    if stage == "claude":
        emit_document(evidence / "claude.before.json", snapshot(repo))
        # Read the bytes actually delivered by the parent over stdin.
        (evidence / "claude.diff").write_bytes(sys.stdin.buffer.read())
    (evidence / f"{stage}.ready").write_text(str(time.time()), encoding="ascii")

    if outcome in ("timeout", "cancelled"):
        time.sleep(SURVIVE_SECONDS)
        (evidence / f"{stage}.survived").touch()
        return 19
    if outcome != "ok":
        print(json.dumps({"error": outcome, "message": DIAGNOSTICS[outcome]}))
        return 7
    if stage == "codex":
        (repo / FIXTURE_FILE).write_bytes(AFTER)
        item = {"type": "thread.started", "thread_id": SESSION[stage]}
    else:
        if fault == "review-write":
            (repo / "unexpected.txt").touch()
        item = {"type": "result", "session_id": SESSION[stage], "result": REVIEW}
    print(json.dumps(item))
    return 0


def launch(request, manifest, stage, expected, fault, patch=b""):
    evidence = Path(request["evidence"])
    with (evidence / f"{stage}.provider.stdout").open("w+b") as output:
        with subprocess.Popen(
            [sys.executable, "-B", __file__, "provider", stage, expected, fault, str(manifest)],
            cwd=request["repo"], stdin=subprocess.PIPE, stdout=output,
        ) as child:
            outcome = None
            try:
                child.stdin.write(patch)
                child.stdin.close()
                deadline = time.monotonic() + request["timeout_ms"] / 1000
                cancel_file = Path(request["cancel_request"])
                while child.poll() is None:
                    if cancel_file.exists():
                        outcome = "cancelled"
                        break
                    if time.monotonic() >= deadline:
                        outcome = "timeout"
                        break
                    time.sleep(0.015)
            finally:
                if child.poll() is None:
                    child.kill()
                child.wait()
        if outcome:
            return {"error": outcome, "message": DIAGNOSTICS[outcome]}
        output.seek(0)
        result = json.load(output)
        if child.returncode != 0 and "error" not in result:
            raise RuntimeError(f"{stage} returned {child.returncode} without a diagnostic")
        return result


def relay(request, manifest, fault):
    target_stage, expected = CASES[request["case"]]
    stage = "codex"
    result = launch(request, manifest, stage, expected if target_stage == stage else "ok", fault)
    if "error" not in result:
        print("Codex session", "wrong-id" if fault == "wrong-id" else result["thread_id"])
        stage = "claude"
        patch = git_diff(Path(request["repo"]))
        if fault == "bad-patch":
            patch += b"\n"
        result = launch(request, manifest, stage, expected, fault, patch)
    elif fault == "early-review":
        (Path(request["evidence"]) / "claude.ready").touch()
    outcome = result.get("error", "ok")
    normalized = {"status": outcome, "stage": stage, "terminal_ok": outcome == "ok"}
    if outcome == "ok":
        print("Claude session", result["session_id"])
        print(result["result"])
    else:
        normalized["diagnostic"] = result["message"]
        print(f"{stage}: {result['message']}", file=sys.stderr)
    emit_document(Path(request["evidence"]) / "result.json", normalized)
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    manifest = Path(sys.argv[-1])
    request = json.loads(manifest.read_text(encoding="utf-8"))
    if sys.argv[1] == "provider":
        raise SystemExit(provider(request, *sys.argv[2:-1]))
    if sys.argv[1] == "relay":
        fault = sys.argv[2] if len(sys.argv) == 4 else ""
        raise SystemExit(relay(request, manifest, fault))
    raise SystemExit("expected relay or provider")
