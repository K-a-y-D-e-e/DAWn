"""The versioned JSON API. See "Backend API" in SPEC.md."""

import secrets
import threading
import time

from fastapi import FastAPI, Request
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse
from starlette.middleware.trustedhost import TrustedHostMiddleware

from . import builtin_planner
from .drummer import load_drummer
from .errors import BackendError
from .melodist import load_melodist
from .models import MAX_SEED, Analysis, AnalysisRequest, Beat, BeatRequest, EngineStatus, Health
from .render import render_beat

CLIENT_HEADER = "x-ai-daw"


class Activity:
    """Knows how long the service has had nothing to do."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._running = 0
        self._last = time.monotonic()

    def __enter__(self) -> None:
        with self._lock:
            self._running += 1

    def __exit__(self, *_) -> None:
        with self._lock:
            self._running -= 1
            self._last = time.monotonic()

    def is_idle(self, seconds: float) -> bool:
        with self._lock:
            return self._running == 0 and time.monotonic() - self._last >= seconds


def _error(status: int, code: str, message: str) -> JSONResponse:
    return JSONResponse({"schema": "ai-daw.error", "version": 1, "code": code, "message": message}, status)


def create_app() -> FastAPI:
    app = FastAPI(title="AI Driven DAW backend", docs_url=None, redoc_url=None, openapi_url=None)
    app.state.activity = Activity()

    @app.middleware("http")
    async def guard(request: Request, call_next):
        # Web pages cannot send this header to another site without permission, which is never
        # given here. Without it, any open page could use the service and the user's API key.
        if CLIENT_HEADER not in request.headers:
            return _error(403, "forbidden", "This service only answers AI Driven DAW.")

        with app.state.activity:
            return await call_next(request)

    # Stops a web page from reaching the service through its own domain name.
    app.add_middleware(TrustedHostMiddleware, allowed_hosts=["127.0.0.1", "localhost"])

    @app.exception_handler(BackendError)
    async def on_backend_error(_: Request, error: BackendError):
        return _error(error.status, error.code, error.message)

    @app.exception_handler(RequestValidationError)
    async def on_invalid_request(_: Request, error: RequestValidationError):
        first = error.errors()[0]
        field = ".".join(str(part) for part in first["loc"] if part != "body")
        return _error(422, "invalid_request", f"{field}: {first['msg']}" if field else first["msg"])

    @app.exception_handler(Exception)
    async def on_unexpected_error(_: Request, __: Exception):
        return _error(500, "internal", "The co-producer had an unexpected problem.")

    @app.get("/v1/health")
    def health() -> Health:
        return Health(
            engines=[
                EngineStatus(id="builtin", available=True, message="Works offline"),
                EngineStatus(id="model", available=True, message="Works offline"),
            ]
        )

    # Not async, so that a slow request runs in a worker thread and health still answers.
    @app.post("/v1/beats")
    def create_beat(request: BeatRequest) -> Beat:
        seed = secrets.randbelow(MAX_SEED + 1) if request.seed is None else request.seed
        uses_models = request.engine == "model"
        drummer = load_drummer() if uses_models else None
        melodist = load_melodist() if uses_models else None
        plan = builtin_planner.plan_beat(request.prompt, seed, drummer, melodist)
        # The model has not learned every genre. The beat says who played its drums.
        return render_beat(plan, "model" if plan.uses_model() else "builtin", seed)

    @app.post("/v1/analyses")
    def create_analysis(request: AnalysisRequest) -> Analysis:
        # Imported here because it is slow, and most requests do not need it.
        from .analysis import analyze

        return analyze(request.path)

    return app
