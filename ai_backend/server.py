"""Runs the API on this computer only."""

import threading
import time

import uvicorn
from fastapi import FastAPI

from .api import create_app

HOST = "127.0.0.1"  # never reachable from other computers
DEFAULT_PORT = 47830


def serve(port: int = DEFAULT_PORT, idle_exit_seconds: float = 0) -> None:
    app = create_app()
    server = uvicorn.Server(uvicorn.Config(app, host=HOST, port=port, log_level="warning"))

    if idle_exit_seconds > 0:
        threading.Thread(target=_stop_when_idle, args=(app, server, idle_exit_seconds), daemon=True).start()

    server.run()


def _stop_when_idle(app: FastAPI, server: uvicorn.Server, seconds: float) -> None:
    while not app.state.activity.is_idle(seconds):
        time.sleep(min(seconds, 5))

    server.should_exit = True
