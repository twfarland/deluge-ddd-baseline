"""Bounded subprocess execution and Pi 1.0 JSONL interpretation (stdlib only)."""

from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import queue
import signal
import subprocess
import threading
import time


class RunError(RuntimeError):
    pass


@dataclass
class PiStream:
    max_tokens: int
    max_requests: int
    max_cost: float | None = None
    tokens: int = 0
    requests: int = 0
    cost: float = 0.0
    cost_known: bool = True
    settled: bool = False
    last_assistant: dict | None = None
    partial_tokens: int = 0
    partial_cost: float = 0.0

    def __post_init__(self):
        if self.max_tokens <= 0 or self.max_requests <= 0:
            raise RunError("no remaining token/request budget")
        if self.max_cost is not None and self.max_cost <= 0:
            raise RunError("no remaining reported cost budget")

    def usage(self, usage):
        if not isinstance(usage, dict):
            raise RunError("missing model usage; cannot enforce token budget")
        tokens = usage.get("totalTokens")
        if not isinstance(tokens, int) or isinstance(tokens, bool) or tokens < 0:
            raise RunError("invalid totalTokens")
        cost = usage.get("cost", {}).get("total") if isinstance(usage.get("cost"), dict) else None
        valid = isinstance(cost, (int, float)) and not isinstance(cost, bool) and math.isfinite(cost) and cost >= 0
        if not valid or (tokens > 0 and cost == 0):
            self.cost_known = False  # Explicit token/request fallback remains active.
            cost = 0.0
        return tokens, float(cost)

    def limits(self):
        if self.tokens + self.partial_tokens > self.max_tokens:
            raise RunError("token budget exceeded")
        if self.requests > self.max_requests:
            raise RunError("request budget exceeded")
        if self.max_cost is not None and self.cost + self.partial_cost > self.max_cost:
            raise RunError("reported cost budget exceeded")

    def feed(self, event):
        if not isinstance(event, dict) or not isinstance(event.get("type"), str):
            raise RunError("invalid JSONL event")
        kind = event["type"]
        if kind == "agent_start":
            self.settled = False
        elif kind == "message_start" and event.get("message", {}).get("role") == "assistant":
            self.requests += 1
            self.partial_tokens = 0
            self.partial_cost = 0.0
            self.settled = False
        elif kind == "message_update" and event.get("usage") is not None:
            self.partial_tokens, self.partial_cost = self.usage(event["usage"])
        elif kind == "message_end":
            message = event.get("message", {})
            if message.get("role") == "assistant":
                tokens, cost = self.usage(message.get("usage"))
                self.tokens += tokens
                self.cost += cost
                self.partial_tokens = 0
                self.partial_cost = 0.0
                self.last_assistant = message
            elif message.get("role") == "toolResult" and message.get("usage"):
                tokens, cost = self.usage(message["usage"])
                self.tokens += tokens
                self.cost += cost
        elif kind == "compaction_end" and event.get("result", {}).get("usage"):
            tokens, cost = self.usage(event["result"]["usage"])
            self.tokens += tokens
            self.cost += cost
        elif kind == "entry_appended":
            entry = event.get("entry", {})
            if entry.get("type") == "usage" and entry.get("usage"):
                tokens, cost = self.usage(entry["usage"])
                self.tokens += tokens
                self.cost += cost
        elif kind == "agent_settled":
            self.settled = True
        self.limits()

    def finish(self, returncode):
        if returncode != 0:
            raise RunError(f"Pi process exited {returncode}")
        if not self.settled:
            raise RunError("Pi exited without agent_settled")
        if not self.last_assistant or self.last_assistant.get("stopReason") != "stop":
            reason = (self.last_assistant or {}).get("stopReason", "no assistant message")
            raise RunError(f"Pi did not finish successfully: {reason}")
        if self.requests == 0:
            raise RunError("no assistant request observed")
        return "\n".join(x.get("text", "") for x in self.last_assistant.get("content", []) if x.get("type") == "text")

    def summary(self):
        return {"tokens": self.tokens, "requests": self.requests, "reported_cost": self.cost,
                "cost_known": self.cost_known, "settled": self.settled}


def kill_tree(process):
    """Kill descendants as well as the root; Docker is additionally removed by caller."""
    if os.name == "nt":
        subprocess.run(["taskkill", "/PID", str(process.pid), "/T", "/F"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=15, check=False)
    else:
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
    try:
        process.kill()
    except ProcessLookupError:
        pass


@dataclass
class ProcessResult:
    returncode: int
    seconds: float
    stdout: Path
    stderr: Path
    error: str | None = None


def run_process(argv, cwd, log_dir, timeout, on_event=None, max_bytes=64 * 1024 * 1024):
    """Drain both pipes as bytes; split JSON only on LF, never Unicode separators."""
    log_dir = Path(log_dir)
    log_dir.mkdir(parents=True, exist_ok=True)
    stdout, stderr = log_dir / "stdout.log", log_dir / "stderr.log"
    chunks = queue.Queue(maxsize=64)
    stopped = threading.Event()
    started = time.monotonic()
    popen_options = {"start_new_session": True} if os.name != "nt" else {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
    process = subprocess.Popen(argv, cwd=cwd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, **popen_options)

    def enqueue(value):
        while not stopped.is_set():
            try:
                chunks.put(value, timeout=0.1)
                return
            except queue.Full:
                pass

    def drain(pipe, name):
        try:
            while not stopped.is_set():
                chunk = os.read(pipe.fileno(), 65536)
                if not chunk:
                    break
                enqueue((name, chunk))
        finally:
            pipe.close()
            enqueue((name, None))

    for pipe, name in ((process.stdout, "stdout"), (process.stderr, "stderr")):
        threading.Thread(target=drain, args=(pipe, name), daemon=True).start()
    error, pending, total, closed = None, b"", 0, set()
    try:
        with stdout.open("wb") as out, stderr.open("wb") as err:
            while len(closed) < 2:
                if time.monotonic() - started > timeout:
                    raise RunError(f"process timeout after {timeout}s")
                try:
                    name, chunk = chunks.get(timeout=0.1)
                except queue.Empty:
                    continue
                if chunk is None:
                    closed.add(name)
                    continue
                total += len(chunk)
                if total > max_bytes:
                    raise RunError("output limit exceeded")
                (out if name == "stdout" else err).write(chunk)
                if name == "stdout" and on_event:
                    pending += chunk
                    while b"\n" in pending:
                        line, pending = pending.split(b"\n", 1)
                        if not line.rstrip(b"\r"):
                            raise RunError("blank JSONL record")
                        on_event(json.loads(line.rstrip(b"\r").decode("utf-8")))
                    if len(pending) > 8 * 1024 * 1024:
                        raise RunError("JSONL record too large")
            if on_event and pending:
                raise RunError("unterminated JSONL record")
            remaining = timeout - (time.monotonic() - started)
            process.wait(timeout=max(0.01, remaining))
    except (Exception, KeyboardInterrupt) as exc:
        error = str(exc) or type(exc).__name__
        stopped.set()
        kill_tree(process)
        process.wait(timeout=20)
    return ProcessResult(process.returncode, time.monotonic() - started, stdout, stderr, error)
