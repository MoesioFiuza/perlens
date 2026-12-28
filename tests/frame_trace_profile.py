#!/usr/bin/env python3
"""A–F comparison with a paced synthetic producer, offscreen and isolated."""
import errno
import os
from pathlib import Path
import re
import socket
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time


def main():
    app = Path(sys.argv[1]).resolve()
    pid = os.getpid()
    start = int(Path("/proc/self/stat").read_text().rsplit(")", 1)[1].split()[19])
    with tempfile.TemporaryDirectory(prefix="pfprofile-") as root:
        db = Path(root) / "data/perflens/live/sessions.sqlite"
        fixture = ""
        for mode in "ABCDEFG":
            env = dict(os.environ, XDG_RUNTIME_DIR=root, XDG_DATA_HOME=root + "/data",
                       XDG_CONFIG_HOME=root + "/config", XDG_CACHE_HOME=root + "/cache",
                       QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software",
                       PERFLENS_DEMO="0", PERFLENS_FRAME_CAPTURE="0" if mode == "A" else "1",
                       PERFLENS_FRAME_TRACE_PROFILE=mode, PERFLENS_FRAME_TRACE_TEST_SESSION=fixture)
            log = Path(root) / (mode + ".log")
            with log.open("w") as out, subprocess.Popen((app, "--frame-trace-smoke"), env=env,
                                                       stdout=out, stderr=out) as proc:
                try:
                    deadline = time.monotonic() + 6
                    while "PROFILE_READY" not in (output := log.read_text()):
                        assert proc.poll() is None and time.monotonic() < deadline, output
                        time.sleep(.025)
                    sock = None
                    if mode != "A":
                        addr = re.search(r"PERFLENS_FRAME_SOCKET=(.+)", output)[1]
                        sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM | socket.SOCK_NONBLOCK)
                        sock.connect(addr)
                    drops = 0
                    epoch = time.monotonic()
                    for seq in range(1, 960 + 1):
                        time.sleep(max(0, epoch + (seq-1)/120 - time.monotonic()))
                        if sock is None:
                            continue
                        if mode == "G" and seq == 400:
                            continue
                        ns = time.monotonic_ns()
                        msg = struct.pack("<IHHII9QiI", 0x31464C50, 1, 240, pid, 2, start,
                                          1, 1, 1, seq, ns, ns, 0, drops, 0, 1)
                        msg += struct.pack("<QIi", 1, seq % 3, 0) + bytes(7*16 + 16)
                        assert len(msg) == 240
                        try:
                            sock.send(msg)
                        except OSError as exc:
                            if exc.errno not in (errno.EAGAIN, errno.ENOBUFS):
                                raise
                            drops += 1
                    if sock:
                        sock.close()
                    procstat = Path(f"/proc/{proc.pid}/stat").read_text().rsplit(")", 1)[1].split()
                    cpu = (int(procstat[11]) + int(procstat[12])) / os.sysconf("SC_CLK_TCK")
                    memory = Path(f"/proc/{proc.pid}/smaps_rollup").read_text()
                    rss, pss = (int(re.search(fr"^{label}:\s+(\d+)", memory, re.M)[1]) for label in ("Rss", "Pss"))
                    assert proc.wait(timeout=5) == 0, log.read_text()
                    metrics = re.search(r"^profile_ms=.*", log.read_text(), re.M)[0]
                    print(f"{mode}: cpu_snapshot_s={cpu:.3f} rss_kib={rss} pss_kib={pss} producer_drops={drops} {metrics}",
                          flush=True)
                    if mode == "E":
                        assert "exact=1" in metrics
                    if mode == "F":
                        assert "paints=0" in metrics and "received=960" in metrics
                    if mode == "G":
                        assert "received=959" in metrics and "ui_missing=1" in metrics and "ui_degraded=1" in metrics
                    if mode == "D":
                        with sqlite3.connect(db.resolve().as_uri() + "?mode=ro", uri=True) as con:
                            fixture, count = con.execute("SELECT session_id,count(*) FROM frame_calls").fetchone()
                            assert fixture and count == 960, count
                            assert con.execute("SELECT count(*) FROM session_markers "
                                               "WHERE title='Marco sintético'").fetchone()[0] == 1
                finally:
                    if proc.poll() is None:
                        proc.terminate()
                        proc.wait(timeout=5)


if __name__ == "__main__":
    main()
