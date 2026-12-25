import pytest
from fastapi.testclient import TestClient

from ai_backend.api import Activity, create_app

REQUEST = {"schema": "ai-daw.beat-request", "version": 1, "prompt": "dark trap", "seed": 3}


@pytest.fixture
def client():
    return TestClient(create_app(), base_url="http://127.0.0.1", headers={"X-AI-DAW": "1"})


def test_health(client):
    engines = client.get("/v1/health").json()["engines"]
    assert [(engine["id"], engine["available"]) for engine in engines] == [("builtin", True), ("model", True)]


def test_beat(client):
    response = client.post("/v1/beats", json=REQUEST)
    assert response.status_code == 200
    beat = response.json()
    assert (beat["schema"], beat["version"], beat["seed"], beat["engine"]) == ("ai-daw.beat", 1, 3, "builtin")
    assert beat["patterns"][0]["drums"]["schema"] == "ai-daw.step-pattern"
    assert client.post("/v1/beats", json=REQUEST).json() == beat

    without_seed = {k: v for k, v in REQUEST.items() if k != "seed"}
    assert client.post("/v1/beats", json=without_seed).json()["seed"] >= 0


def test_the_beat_says_who_played_the_drums(client):
    for prompt, engine in (("dusty boom bap", "model"), ("dark trap", "model"), ("uk drill", "builtin")):
        beat = client.post("/v1/beats", json={**REQUEST, "prompt": prompt, "engine": "model"}).json()
        assert beat["engine"] == engine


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
