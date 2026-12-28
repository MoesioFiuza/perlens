#!/usr/bin/env python3
"""Isolated integration checks for the 0.7.1 receiver and writer."""

import os
from pathlib import Path
import re
import signal
import sqlite3
import subprocess
import sys
import tempfile
import time


def main():
    receiver = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory(prefix="pl072-") as root:
        db = Path(root) / "data/perflens/demo/sessions.sqlite"
        env = dict(os.environ, XDG_RUNTIME_DIR=root, XDG_DATA_HOME=root + "/data")

        def run(*args):
            return subprocess.check_output((receiver, *args), env=env, text=True)

        def recording(out):
            return re.search(r"sessão=([0-9a-f]+)", out)[1]

        print(run("--self-test"), end="")
        for rate in (30, 60, 120, 144, 165, 240, 360):
            out = run("--synthetic", str(rate), "3", "1", "--record")
            assert f"persistidos={3 * rate} não_persistidos=0" in out
            sid = recording(out)
            replay = run("--replay", str(db), sid)
            assert f"observações={3 * rate} " in replay
            assert f"intervalos_totais={3 * rate - 1}" in replay
            page = run("--replay", str(db), sid, "0", str(2**63 - 1), "0")
            assert page.count("\nid=") == min(rate * 3, 1024)
            with sqlite3.connect(db) as con:
                count, span, valid = con.execute(
                    "SELECT count(*), max(entry)-min(entry), count(DISTINCT seq) "
                    "FROM frame_calls WHERE session_id=?", (sid,)
                ).fetchone()
                assert count == valid == 3 * rate and span > 2_900_000_000
                queue = con.execute("SELECT pid,process_start,instance,device,queue FROM frame_queues "
                                    "WHERE session_id=?", (sid,)).fetchone()
            exact = run("--replay-exact", str(db), sid, *map(str, queue), "1")
            assert f" intervalos={count - 1} " in exact and "replay_exato=1" in exact
            print(f"{rate}/s: {count} chamadas, {count - 1} intervalos; replay e página OK")

        # An interrupted recording must be repaired by the next exclusive writer.
        with subprocess.Popen((receiver, "--synthetic", "120", "20", "2", "--record"),
                              start_new_session=True, env=env, stdout=subprocess.PIPE,
                              text=True) as proc:
            interrupted = recording(proc.stdout.readline())
            try:
                deadline = time.monotonic() + 8
                while True:
                    with sqlite3.connect(db) as con:
                        persisted = con.execute("SELECT count(*) FROM frame_calls WHERE session_id=?",
                                                (interrupted,)).fetchone()[0]
                    if persisted > 0:
                        break
                    if time.monotonic() >= deadline:
                        raise AssertionError("o writer não publicou um lote durante a gravação")
                    time.sleep(.1)
                out = run("--replay", str(db), interrupted)
                assert "estado=recording" in out and "incompleta=1" in out
                refused = subprocess.run((receiver, "--synthetic", "30", "1", "--record"),
                                         env=env, capture_output=True, text=True, timeout=5)
                assert refused.returncode != 0 and "exclusão" in refused.stderr
            finally:
                os.killpg(proc.pid, signal.SIGKILL)
                proc.wait(timeout=5)

        repaired = recording(run("--synthetic", "30", "1", "--record"))
        with sqlite3.connect(db) as con:
            assert con.execute("PRAGMA integrity_check").fetchone() == ("ok",)
            assert con.execute("SELECT state FROM sessions WHERE id=?", (interrupted,)).fetchone() == ("interrupted",)
            assert con.execute("SELECT count(*) FROM frame_calls WHERE session_id=?",
                               (interrupted,)).fetchone()[0] >= persisted
        print("Replay simultâneo, exclusividade e recuperação de encerramento abrupto: OK")

        # Build a v2-shaped fixture from a SQLite backup, never the active database.
        legacy = Path(root) / "legacy/perflens/demo/sessions.sqlite"
        legacy.parent.mkdir(parents=True)
        with sqlite3.connect(db) as con, sqlite3.connect(legacy) as copy:
            con.backup(copy)
            copy.execute("DROP TABLE frame_calls")
            copy.execute("DROP TABLE frame_queues")
            copy.execute("DROP TABLE frame_origins")
            copy.execute("UPDATE schema_metadata SET value='2' WHERE key='schema_version'")
            prior = copy.execute("SELECT id,state FROM sessions ORDER BY id").fetchall()
        assert "schema anterior" in run("--replay", str(legacy), repaired)
        env["XDG_DATA_HOME"] = str(Path(root) / "legacy")
        latest = recording(run("--synthetic", "30", "1", "--record"))
        with sqlite3.connect(legacy) as copy:
            assert copy.execute("PRAGMA integrity_check").fetchone() == ("ok",)
            assert copy.execute("SELECT value FROM schema_metadata WHERE key='schema_version'").fetchone() == ("3",)
            assert copy.execute("SELECT id,state FROM sessions WHERE id<>? ORDER BY id", (latest,)).fetchall() == prior
            assert copy.execute("SELECT count(*) FROM frame_calls WHERE session_id=?",
                                (latest,)).fetchone() == (30,)
        print("Migração isolada v2→v3 com preservação das sessões anteriores: OK")


if __name__ == "__main__":
    main()
