#!/usr/bin/env python3
"""Compare equivalent one-stream SQLite row and block prototypes on scratch data."""

from pathlib import Path
import resource
import sqlite3
import struct
import sys
import tempfile
import time
import zlib

HEADER = struct.Struct("<4sIQQ")
FRAME = struct.Struct("<QQQQQiiB")
TARGET = struct.Struct("<QIi")
TOTAL = 108_000
BATCH = 720
BLOCK = 128


def io_bytes():
    for line in Path("/proc/self/io").read_text().splitlines():
        if line.startswith("write_bytes:"):
            return int(line.split()[1])
    return 0


def main():
    mode, directory = sys.argv[1:3]
    with tempfile.TemporaryDirectory(dir=directory, prefix="frame-bench-") as root:
        db = Path(root) / "bench.sqlite"
        wal = Path(str(db) + "-wal")
        con = sqlite3.connect(db)
        con.executescript("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=0;")
        if mode == "rows":
            con.executescript("""
                CREATE TABLE streams(id INTEGER PRIMARY KEY, session_id TEXT, pid INTEGER, start INTEGER,
                    instance INTEGER, device INTEGER, queue INTEGER);
                CREATE TABLE data(id INTEGER PRIMARY KEY, session_id TEXT, stream INTEGER, epoch INTEGER,
                    seq INTEGER, entry INTEGER,
                    duration INTEGER, delay INTEGER, dropped INTEGER, result INTEGER, flags INTEGER, targets BLOB);
                CREATE INDEX session ON data(session_id,id);
                CREATE INDEX queue ON data(stream,id);
                INSERT INTO streams VALUES (1,'session',27,42,1,1,1);
            """)
        elif mode == "blocks":
            con.executescript("""
                CREATE TABLE streams(id INTEGER PRIMARY KEY, session_id TEXT, epoch INTEGER, pid INTEGER,
                    start INTEGER, instance INTEGER, device INTEGER, queue INTEGER);
                CREATE TABLE data(id INTEGER PRIMARY KEY, stream INTEGER, first INTEGER, last INTEGER, data BLOB);
                CREATE INDEX blocks ON data(stream,id);
                INSERT INTO streams VALUES (1,'session',1,27,42,1,1,1);
            """)
        else:
            raise SystemExit("use rows ou blocks")
        entry = lambda i: 1_000_000_000 + i * 2_777_778
        targets = lambda i: TARGET.pack(5, i % 3, 0) + (TARGET.pack(6, i % 3, 0) if i % 2 else b"")
        peak_wal = 0
        before_io = io_bytes()
        start = time.process_time()
        for offset in range(0, TOTAL, BATCH):
            with con:
                if mode == "rows":
                    con.executemany("INSERT INTO data VALUES(NULL,?,?,?,?,?,?,?,?,?,?,?)", (
                        ("session", 1, 1, i + 1, entry(i), 1500, 9000, 0, 0, 2, targets(i))
                        for i in range(offset, offset + BATCH)))
                else:
                    for first in range(offset, offset + BATCH, BLOCK):
                        last = min(first + BLOCK, offset + BATCH)
                        out = bytearray(HEADER.pack(b"PLB1", last - first, entry(first), entry(last - 1)))
                        for i in range(first, last):
                            t = targets(i)
                            out += FRAME.pack(i + 1, entry(i) - entry(first), 1500, 9000, 0, 0, 2, len(t) // 16)
                            out += t
                        out += struct.pack("<I", zlib.crc32(out))
                        con.execute("INSERT INTO data VALUES(NULL,1,?,?,?)", (entry(first), entry(last - 1), out))
            peak_wal = max(peak_wal, wal.stat().st_size)
            if wal.stat().st_size >= 8 * 1024**2:
                assert con.execute("PRAGMA wal_checkpoint(TRUNCATE)").fetchone()[0] == 0
        assert con.execute("PRAGMA wal_checkpoint(TRUNCATE)").fetchone()[0] == 0
        write_cpu = time.process_time() - start
        written = io_bytes() - before_io
        start = time.process_time()
        n = checksum = 0
        if mode == "rows":
            for seq, ts, t in con.execute("SELECT seq,entry,targets FROM data ORDER BY id"):
                n += 1
                checksum += seq + ts + sum(x[0] for x in TARGET.iter_unpack(t))
        else:
            for (blob,) in con.execute("SELECT data FROM data ORDER BY id"):
                magic, count, base, end = HEADER.unpack_from(blob)
                assert magic == b"PLB1" and 1 <= count <= BLOCK
                assert zlib.crc32(blob[:-4]) == struct.unpack_from("<I", blob, len(blob) - 4)[0]
                offset = HEADER.size
                for _ in range(count):
                    seq, delta, _, _, _, _, _, nt = FRAME.unpack_from(blob, offset)
                    offset += FRAME.size
                    assert 1 <= nt <= 2 and offset + nt * TARGET.size <= len(blob) - 4
                    checksum += seq + base + delta
                    for _ in range(nt):
                        checksum += TARGET.unpack_from(blob, offset)[0]
                        offset += TARGET.size
                    n += 1
                assert offset == len(blob) - 4 and base + delta == end
        assert n == TOTAL
        expected = sum(i + 1 + entry(i) + 5 + (6 if i % 2 else 0) for i in range(TOTAL))
        assert checksum == expected
        print(f"{mode} n={n} db={db.stat().st_size} wal_pico={peak_wal} write_bytes={written} "
              f"CPU_gravação_s={write_cpu:.3f} CPU_replay_s={time.process_time() - start:.3f} "
              f"RSS_pico_KiB={resource.getrusage(resource.RUSAGE_SELF).ru_maxrss}")
        con.close()


if __name__ == "__main__":
    main()
