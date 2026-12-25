import json
from types import SimpleNamespace
from typing import Any

import anthropic
import httpx2
import pytest
from fastapi.testclient import TestClient

from ai_backend import claude_planner
from ai_backend.api import Activity, create_app
from ai_backend.builtin_planner import plan_beat

REQUEST = {"schema": "ai-daw.beat-request", "version": 1, "prompt": "dark trap", "seed": 3}


@pytest.fixture
def client():
    return TestClient(create_app(), base_url="http://127.0.0.1", headers={"X-AI-DAW": "1"})


def test_health(client, monkeypatch, tmp_path):
    for name in ("ANTHROPIC_API_KEY", "ANTHROPIC_AUTH_TOKEN"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setattr(claude_planner.Path, "home", lambda: tmp_path)

    def engines():
        return {e["id"]: e["available"] for e in client.get("/v1/health").json()["engines"]}

    assert engines() == {"builtin": True, "claude": False}
    monkeypatch.setenv("ANTHROPIC_API_KEY", "test")
    assert engines() == {"builtin": True, "claude": True}


def test_beat(client):
    response = client.post("/v1/beats", json=REQUEST)
    assert response.status_code == 200
    beat = response.json()
    assert (beat["schema"], beat["version"], beat["seed"], beat["engine"]) == ("ai-daw.beat", 1, 3, "builtin")
    assert beat["patterns"][0]["drums"]["schema"] == "ai-daw.step-pattern"
    assert client.post("/v1/beats", json=REQUEST).json() == beat

    without_seed = {k: v for k, v in REQUEST.items() if k != "seed"}
    assert client.post("/v1/beats", json=without_seed).json()["seed"] >= 0


@pytest.mark.parametrize(
    "change",
    [{"schema": "other"}, {"version": 2}, {"prompt": "  "}, {"prompt": "x" * 2001}, {"engine": "x"}, {"extra": 1}],
)
def test_invalid_requests(client, change):
    response = client.post("/v1/beats", json=REQUEST | change)
    assert response.status_code == 422
    assert response.json()["schema"] == "ai-daw.error"


def test_web_pages_cannot_use_the_service():
    app = create_app()
    assert TestClient(app, base_url="http://127.0.0.1").post("/v1/beats", json=REQUEST).status_code == 403
    assert (
        TestClient(app, base_url="http://evil.example", headers={"X-AI-DAW": "1"}).get("/v1/health").status_code == 400
    )

    preflight = TestClient(app, base_url="http://127.0.0.1").options(
        "/v1/beats", headers={"Origin": "http://evil.example", "Access-Control-Request-Headers": "x-ai-daw"}
    )
    assert "access-control-allow-origin" not in preflight.headers


def test_activity():
    activity = Activity()
    assert activity.is_idle(0)
    with activity:
        assert not activity.is_idle(0)
    assert activity.is_idle(0) and not activity.is_idle(60)


def ask_claude(client, monkeypatch, answer):
    def request_plan(prompt, seed):
        if isinstance(answer, Exception):
            raise answer
        return answer

    monkeypatch.setattr(claude_planner, "_request_plan", request_plan)
    return client.post("/v1/beats", json=REQUEST | {"engine": "claude"})


def test_claude_plan_is_used(client, monkeypatch):
    plan = plan_beat("house in G minor", 1)
    beat = ask_claude(client, monkeypatch, SimpleNamespace(stop_reason="end_turn", parsed_output=plan)).json()
    assert (beat["engine"], beat["key"]["root"], len(beat["patterns"])) == ("claude", "G", len(plan.patterns))


def api_error(kind, status, message="Nope"):
    response = httpx2.Response(status, request=httpx2.Request("POST", "https://api.anthropic.com"))
    return kind(message, response=response, body={"error": {"message": message}})


@pytest.mark.parametrize(
    ("answer", "status", "code"),
    [
        (SimpleNamespace(stop_reason="refusal", parsed_output=None), 422, "declined"),
        (SimpleNamespace(stop_reason="max_tokens", parsed_output=None), 502, "bad_answer"),
        (SimpleNamespace(stop_reason="schema_enforcement_failed", parsed_output=None), 502, "bad_answer"),
        (ValueError("cut off"), 502, "bad_answer"),
        (TypeError("Could not resolve authentication method."), 401, "no_key"),
        (api_error(anthropic.AuthenticationError, 401), 401, "bad_key"),
        (api_error(anthropic.RateLimitError, 429), 429, "rate_limit"),
        (api_error(anthropic.BadRequestError, 400, "Your credit balance is too low"), 502, "claude_error"),
        (anthropic.APIConnectionError(request=httpx2.Request("POST", "https://x")), 504, "no_connection"),
    ],
)
def test_claude_problems_are_explained(client, monkeypatch, answer, status, code):
    response = ask_claude(client, monkeypatch, answer)
    assert (response.status_code, response.json()["code"]) == (status, code)
    if code == "claude_error":
        assert "credit" in response.json()["message"]


def test_the_real_request_matches_the_sdk(client, monkeypatch):
    """Runs the SDK against a fake server, so a wrong parameter or schema fails here."""
    sent: dict[str, Any] = {}
    plan = plan_beat("trap", 1)

    def answer(request):
        sent.update(json.loads(request.content), headers=request.headers)
        text = plan.model_dump_json()
        return httpx2.Response(
            200,
            json={
                "id": "msg_1", "type": "message", "role": "assistant", "model": "claude-opus-5-6",
                "content": [{"type": "text", "text": text}], "stop_reason": "end_turn", "stop_sequence": None,
                "usage": {"input_tokens": 1, "output_tokens": 1},
            },
        )  # fmt: skip

    real = anthropic.Anthropic
    monkeypatch.setattr(
        claude_planner.anthropic,
        "Anthropic",
        lambda **options: real(
            **options,
            api_key="test",
            base_url="http://fake.test",
            http_client=httpx2.Client(transport=httpx2.MockTransport(answer)),
        ),
    )
    response = client.post("/v1/beats", json=REQUEST | {"engine": "claude"})
    assert response.status_code == 200, response.text
    assert len(response.json()["patterns"]) == len(plan.patterns)
    assert sent["output_config"]["format"]["type"] == "json_schema"
    assert "dark trap" in sent["messages"][0]["content"]
