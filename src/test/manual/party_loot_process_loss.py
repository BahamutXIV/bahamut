"""Manual party-loot process-loss acceptance coordinator. Root supplies fresh native proof per child."""

import argparse
from datetime import datetime
import hashlib
import json
import os
from pathlib import Path
import queue
import secrets
import stat
import subprocess
import sys
import threading
import time


EVENT_PREFIX = "PROCESS_LOSS "


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def plain_path(value):
    path = Path(os.path.abspath(value))
    require(
        path.name != ".env"
        and not path.name.startswith(".env.")
        and "test-env" not in path.name.lower(),
        "credential/env files are outside this workflow",
    )
    for parent in (*reversed(path.parents), path):
        try:
            info = parent.lstat()
        except FileNotFoundError:
            continue
        require(
            not stat.S_ISLNK(info.st_mode)
            and not getattr(info, "st_file_attributes", 0) & 1024,
            "reparse/symlink path is forbidden",
        )
    return path


def sha(path):
    return hashlib.sha256(plain_path(path).read_bytes()).hexdigest()


class Child:
    def __init__(self, owner, role, case, scripts, character=0):
        self.owner, self.role, self.case = owner, role, case
        self.token = secrets.token_hex(16)
        owner.fresh_proof(self.token, role, case)
        require(
            sha(owner.worker) == owner.args.worker_sha256,
            "worker changed before launch",
        )
        self.process = subprocess.Popen(
            [str(owner.worker), role, case, self.token, str(scripts), str(character)],
            cwd=owner.root,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="strict",
            creationflags=subprocess.CREATE_NO_WINDOW,
        )
        self.events = queue.Queue()
        self.last = None

        def read():
            try:
                for line in self.process.stdout:
                    owner.record(
                        {
                            "native_stdout": line,
                            "pid": self.process.pid,
                            "token": self.token,
                        }
                    )
                    if line.startswith(EVENT_PREFIX):
                        self.events.put(json.loads(line[len(EVENT_PREFIX) :]))
            except Exception as error:
                self.events.put({"reader_error": str(error)})
            finally:
                self.events.put({"eof": True})

        self.reader = threading.Thread(target=read, daemon=True)
        self.reader.start()
        owner.children.append(self)
        connected = self.event("CONNECTED")
        require(
            connected["schema"] == owner.proof["schema"]
            and connected["target"] == owner.proof["target"]
            and connected["connection"] > 0
            and connected["in_transaction"] is False,
            "actual connector proof target changed",
        )
        self.connection = connected["connection"]

    def event(self, phase):
        row = self.events.get(timeout=self.owner.args.timeout)
        require(row.get("phase") == phase, "unexpected native event: " + str(row))
        require(
            row.get("pid") == self.process.pid
            and row.get("token") == self.token
            and row.get("role") == self.role
            and row.get("case") == self.case,
            "owned child identity mismatch",
        )
        self.last = row
        return row

    def send(self, action, **fields):
        require(self.process.poll() is None, "owned child already exited")
        self.process.stdin.write(json.dumps({"command": action, **fields}) + "\n")
        self.process.stdin.flush()

    def crash(self):
        expected = {"pre": "PRE_COMMIT", "post": "POST_COMMIT"}.get(self.case)
        require(
            self.role == "grant"
            and expected
            and self.last["phase"] == expected
            and self.process.poll() is None,
            "child is not at its owned OS-loss barrier",
        )
        self.process.kill()  # Popen's exact Windows child handle; never a PID lookup.
        code = self.process.wait(timeout=self.owner.args.timeout)
        self.owner.record(
            {
                "owned_os_loss": self.case,
                "pid": self.process.pid,
                "token": self.token,
                "barrier": expected,
                "exit_code": code,
            }
        )

    def finish(self):
        require(
            self.process.wait(timeout=self.owner.args.timeout) == 0,
            "native child failed",
        )
        self.reader.join(timeout=self.owner.args.timeout)
        require(not self.reader.is_alive(), "native stdout did not close")


class Run:
    def __init__(self, args):
        require(
            os.name == "nt", "this acceptance coordinator owns Windows child handles"
        )
        self.args = args
        self.worker, self.root = plain_path(args.worker), plain_path(args.native_root)
        self.scripts = plain_path(self.root / "scripts")
        self.output = plain_path(args.output)
        require(
            sha(self.worker) == args.worker_sha256 and args.timeout > 0,
            "worker/timeout invalid",
        )
        require(not self.output.exists(), "output directory must be exclusive")
        self.output.mkdir(parents=False)
        self.journal = (self.output / "events.jsonl").open("xb")
        self.lock = threading.Lock()
        self.children = []

    def record(self, row):
        with self.lock:
            self.journal.write(
                (json.dumps(row, ensure_ascii=True) + "\n").encode("ascii")
            )
            self.journal.flush()

    def fresh_proof(self, challenge, role, case):
        issued = time.time()
        print(
            json.dumps(
                {
                    "ROOT_NATIVE_CONNECTOR_PROOF_REQUIRED": challenge,
                    "role": role,
                    "case": case,
                    "worker_sha256": self.args.worker_sha256,
                }
            ),
            flush=True,
        )
        response = json.loads(sys.stdin.readline())
        path = plain_path(response["path"])
        require(
            path.is_relative_to(self.output) and sha(path) == response["sha256"],
            "fresh proof artifact identity differs",
        )
        proof = json.loads(path.read_bytes())
        created = datetime.fromisoformat(proof["created_utc"].replace("Z", "+00:00"))
        require(
            created.tzinfo is not None and issued <= created.timestamp() <= time.time(),
            "proof predates launch challenge",
        )
        require(
            proof["challenge"] == challenge
            and proof["native_exit"] == 0
            and proof["actual_mariadb_connector"] is True
            and proof["worker_sha256"] == self.args.worker_sha256,
            "actual native connector proof is missing",
        )
        original = plain_path(proof["actual_proof_path"])
        require(
            original.is_relative_to(self.output)
            and sha(original) == proof["actual_proof_sha256"],
            "original native proof differs",
        )
        require(
            original.stat().st_mtime >= issued and proof["schema"] and proof["target"],
            "original native proof is stale/unbound",
        )
        if hasattr(self, "proof"):
            require(
                (proof["schema"], proof["target"])
                == (self.proof["schema"], self.proof["target"]),
                "campaign target changed",
            )
        self.proof = proof
        self.record(
            {"fresh_connector_proof": proof, "proof_sha256": response["sha256"]}
        )

    def snapshot(self, steward, action, character, receipt):
        steward.send(action, character=character, receipt=receipt)
        row = steward.event("SNAPSHOT")
        require(row["connection"] == steward.connection, "steward connector changed")
        require(
            row["fenced"] == (action == "fence"), "actual post-loss fence is missing"
        )
        return row

    def overlay(self, npc):
        overlay = self.output / "lua"
        overlay.mkdir()
        identities = []
        for source in sorted(self.scripts.rglob("*")):
            source = plain_path(source)
            relative = source.relative_to(self.scripts)
            target = overlay / relative
            if source.is_dir():
                target.mkdir(exist_ok=True)
            else:
                original = source.read_bytes()
                payload = (
                    plain_path(self.args.probe).read_bytes()
                    if relative.as_posix() == npc["path"]
                    else original
                )
                target.parent.mkdir(parents=True, exist_ok=True)
                with target.open("xb") as stream:
                    stream.write(payload)
                identities.append(
                    {
                        "path": relative.as_posix(),
                        "original_sha256": hashlib.sha256(original).hexdigest(),
                        "overlay_sha256": hashlib.sha256(payload).hexdigest(),
                    }
                )
        changed = [
            row for row in identities if row["original_sha256"] != row["overlay_sha256"]
        ]
        require(
            len(changed) == 1 and changed[0]["path"] == npc["path"],
            "Lua overlay changed more than the selected test NPC",
        )
        self.record({"lua_overlay": identities, "npc": npc})
        return overlay

    def run(self):
        steward = Child(self, "steward", "all", self.scripts)
        npc = steward.event("STEWARD_READY")["npc"]
        overlay = self.overlay(npc)
        for case in ("pre", "post", "lua"):
            steward.send("create")
            fixture = steward.event("FIXTURE")
            character = fixture["character"]
            require(
                fixture["initial"]["quantity"] == 5
                and fixture["initial"]["marker"] is None,
                "seed baseline differs",
            )
            child = Child(self, "grant", case, overlay, character)
            require(
                child.connection != steward.connection,
                "grant reused observer connector",
            )
            child.send("setup", npc=npc)
            target = child.event("TARGET")
            require(
                target["character"] == character and len(target["receipt"]) == 61,
                "target escaped owned fixture",
            )
            receipt = target["receipt"]
            child.send("run")
            before_commit = child.event("PRE_COMMIT")
            require(
                before_commit["connection"] == child.connection
                and before_commit["in_transaction"] is True
                and before_commit["receipt_writes"] == 1
                and before_commit["draws"] == 1,
                "actual before-COMMIT facts missing",
            )
            before = self.snapshot(steward, "snapshot", character, receipt)
            require(
                before["quantity"] == 5 and before["marker"] is None,
                "committed boundary baseline differs",
            )
            if case == "pre":
                child.crash()
                after = self.snapshot(steward, "fence", character, receipt)
                require(
                    after["inventory_hash"] == before["inventory_hash"]
                    and after["marker"] is None,
                    "pre-COMMIT loss failed rollback",
                )
            else:
                child.send("continue")
                event = child.event(
                    "POST_COMMIT" if case == "post" else "COMMIT_ACK_LOST"
                )
                require(
                    event["connection"] == child.connection
                    and event["in_transaction"] is False
                    and event["draws"] == 1,
                    "actual after-COMMIT facts missing",
                )
                saved = self.snapshot(steward, "snapshot", character, receipt)
                marker = {
                    "name_hex": receipt.encode("ascii").hex().upper(),
                    "value": 1,
                    "expiry": 0,
                }
                require(
                    saved["quantity"] == 6
                    and saved["marker"] == marker
                    and saved["inventory_invariants_hash"]
                    == before["inventory_invariants_hash"]
                    and saved["other_vars_hash"] == before["other_vars_hash"],
                    "committed item/receipt bytes differ",
                )
                if case == "post":
                    child.crash()
                    after = self.snapshot(steward, "fence", character, receipt)
                    require(
                        after["raw"] == saved["raw"],
                        "post-COMMIT loss changed saved state",
                    )
                else:
                    child.event("UNRESOLVED")
                    consumed = self.snapshot(steward, "consume", character, receipt)
                    require(
                        consumed["quantity"] == 5 and consumed["marker"] == marker,
                        "legitimate consumption failed",
                    )
                    child.send("lua")
                    for mode in (
                        "canonical",
                        "mixed",
                        "unicode",
                        "clear_o",
                        "clear_percent",
                        "clear_underscore",
                        "clear_empty",
                    ):
                        step = child.event("LUA_STEP")
                        require(
                            step["mode"] == mode
                            and step["pending"] == 1
                            and step["draws"] == 1,
                            "combined Lua sequence differs",
                        )
                    result = child.event("COMBINED_RESULT")
                    require(
                        result["draws"] == 1
                        and result["pending"] == 0
                        and result["ram_quantity"] == 5,
                        "retained retry replayed old outcome",
                    )
                    child.finish()
            if case != "lua":
                restart = Child(self, "restart", case, overlay, character)
                require(
                    restart.connection != child.connection
                    and restart.connection != steward.connection,
                    "restart connector identity differs",
                )
                restart.send("setup", npc=npc, receipt=receipt)
                if case == "post":
                    for mode in (
                        "canonical",
                        "mixed",
                        "unicode",
                        "clear_o",
                        "clear_percent",
                        "clear_underscore",
                        "clear_empty",
                    ):
                        require(
                            restart.event("LUA_STEP")["mode"] == mode,
                            "restart Lua sequence differs",
                        )
                result = restart.event("RESTART_RESULT")
                require(
                    result["draws"] == 0
                    and result["pending"] == 0
                    and result["restored_transaction"] is False,
                    "fresh process restored/rerolled old authority",
                )
                restart.finish()
            final = self.snapshot(steward, "fence", character, receipt)
            expected_marker = marker if case == "post" else None
            require(
                final["quantity"] == 5
                and final["marker"] == expected_marker
                and final["inventory_invariants_hash"]
                == before["inventory_invariants_hash"]
                and final["other_vars_hash"] == before["other_vars_hash"],
                "independent final saved proof differs",
            )
            require(
                all(
                    c.process.poll() is not None
                    for c in self.children
                    if c is not steward
                ),
                "owned child remains live at cleanup",
            )
            steward.send("cleanup", character=character)
            require(
                steward.event("CLEANED")["unrelated"] == fixture["unrelated"],
                "unrelated database values changed",
            )
            self.record({"case_completed": case})
        steward.send("finish")
        steward.event("COMPLETE")
        steward.finish()
        self.record(
            {
                "three_native_cases_completed": True,
                "runtime_acceptance": False,
                "root_finally_revoke_guard_still_required": True,
            }
        )


def main():
    parser = argparse.ArgumentParser()
    for name in ("worker", "worker-sha256", "native-root", "probe", "output"):
        parser.add_argument("--" + name, required=True)
    parser.add_argument("--timeout", type=float, default=120)
    owner = Run(parser.parse_args())
    try:
        owner.run()
    except BaseException as error:
        for child in owner.children:
            if child.process.poll() is None:
                try:
                    child.send("HOLD")
                except (OSError, RuntimeError):
                    pass
        for child in owner.children:
            try:
                child.process.wait(timeout=owner.args.timeout)
                child.reader.join(timeout=owner.args.timeout)
            except subprocess.TimeoutExpired:
                owner.record(
                    {"owned_child_still_live": child.process.pid, "token": child.token}
                )
        owner.record(
            {
                "HELD": str(error),
                "preserve_exact_fixture_rows": True,
                "runtime_acceptance": False,
            }
        )
        raise
    finally:
        owner.journal.close()


if __name__ == "__main__":
    main()
