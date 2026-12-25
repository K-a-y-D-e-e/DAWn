"""Starts the service: `python -m ai_backend`, or `python path/to/ai_backend` from any folder."""

import argparse
import os
import sys
from pathlib import Path

if not __package__:
    # Started by path, so the package's parent is not on the import path yet.
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

# The models are small. More threads only wait for each other, and take time from the audio.
os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")

from ai_backend.server import DEFAULT_PORT, serve


def main() -> None:
    parser = argparse.ArgumentParser(prog="ai_backend", description=__doc__)
    parser.add_argument("--port", type=int, default=DEFAULT_PORT)
    parser.add_argument(
        "--idle-exit",
        type=float,
        default=0,
        metavar="SECONDS",
        help="stop after this long without a request, so that nothing is left running (default: never)",
    )
    options = parser.parse_args()
    serve(options.port, options.idle_exit)


if __name__ == "__main__":
    main()
