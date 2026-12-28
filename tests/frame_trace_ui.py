#!/usr/bin/env python3
"""Isolated UI exercise; never reads or writes the user's Live database."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def main():
    build = Path(sys.argv[1]).resolve()
    shots = str(Path(sys.argv[2]).resolve()) if len(sys.argv) > 2 else ""
    if shots:
        Path(shots).mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="pftrace-") as root:
        env = dict(os.environ, XDG_RUNTIME_DIR=root, XDG_DATA_HOME=root + "/data",
                   XDG_CONFIG_HOME=root + "/config", XDG_CACHE_HOME=root + "/cache",
                   QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software")
        for key in ("PERFLENS_FRAME_CAPTURE", "PERFLENS_DEMO", "PERFLENS_FRAME_TRACE_TEST_SESSION",
                    "PERFLENS_FRAME_TRACE_SCREENSHOTS"):
            env.pop(key, None)

        def ui(*args, **changes):
            output = subprocess.run((build / "perflens", "--frame-trace-smoke", *args), env=env | changes,
                                    check=True, text=True, capture_output=True, timeout=40)
            print(output.stdout, end="")
            if output.stderr:
                print(output.stderr, end="", file=sys.stderr)
            for err in ("TypeError:", "ReferenceError:", "Binding loop", "is not a type", "Unable to assign"):
                assert err not in output.stderr, output.stderr

        ui()
        ui("--demo", PERFLENS_FRAME_TRACE_SCREENSHOTS=shots)
        recorder = build / "perflens-frame-receiver"
        fixture = subprocess.check_output((recorder, "--synthetic", "144", "4", "--record"), env=env,
                                          text=True, timeout=12)
        session_id = re.search(r"sessão=([0-9a-f]+)", fixture)[1]
        ui("--demo", PERFLENS_FRAME_TRACE_TEST_SESSION=session_id, QT_SCALE_FACTOR="1.25")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        print(error.stdout or "", error.stderr or "", file=sys.stderr)
        raise
