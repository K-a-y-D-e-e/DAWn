"""Analyses a synthetic track, for which every answer is known."""

import subprocess

import numpy as np
import pytest
import soundfile
from fastapi.testclient import TestClient

from ai_backend import analysis, separation
from ai_backend.api import create_app
from ai_backend.errors import BackendError
from ai_backend.models import STEPS

RATE = 44100
LEAD = 0.4
KICK, SNARE, HAT = "x------x--x-----", "----x-------x---", "x-x-x-x-x-x-x-x-"
SWUNG_HAT = "xxxxxxxxxxxxxxxx"
F_SHARP_MINOR_CHORDS = [(54, 57, 61), (50, 54, 57), (57, 61, 64), (52, 56, 59)]  # F#m D A E


def make_track(bpm: float, hats: str = HAT, swing: float = 50, bars: int = 12) -> np.ndarray:
    rng = np.random.default_rng(1)
    step = 60 / bpm / 4
    audio = np.zeros(int((LEAD + bars * 16 * step + 1) * RATE))

    def add(time: float, sound: np.ndarray) -> None:
        at = int((LEAD + time) * RATE)
        audio[at : at + len(sound)] += sound

    t = np.arange(int(0.3 * RATE)) / RATE
    noise = rng.standard_normal(len(t))
    sounds = {
        KICK: np.sin(2 * np.pi * (50 * t + 3.3 * (1 - np.exp(-t / 0.03)))) * np.exp(-t / 0.1),
        SNARE: 0.4 * noise * np.exp(-t / 0.07) + 0.4 * np.sin(2 * np.pi * 190 * t) * np.exp(-t / 0.05),
        hats: 0.1 * np.diff(noise, 2, prepend=[0, 0]) * np.exp(-t / 0.02),
    }

    for bar in range(bars):
        for steps, sound in sounds.items():
            for index, symbol in enumerate(steps):
                if symbol == "x":
                    late = (swing / 50 - 1) * step if index % 2 else 0
                    add((bar * 16 + index) * step + late, sound)

        length = np.arange(int(16 * step * RATE)) / RATE
        fade = np.minimum(1, np.minimum(length, length[::-1]) / 0.02)
        chord = F_SHARP_MINOR_CHORDS[bar % 4]
        for note in (chord[0] - 12, *chord):  # with the root in the bass
            pitch = 440 * 2 ** ((note - 69) / 12)
            tone = sum(np.sin(2 * np.pi * pitch * harmonic * length) / harmonic**1.5 for harmonic in range(1, 5))
            add(bar * 16 * step, 0.08 * tone * fade)

    return (0.8 * audio / np.abs(audio).max()).astype("float32")


def steps_of(result: analysis.Analysis, lane: str) -> str:
    found = next(each for each in result.groove.lanes if each.id == lane)
    assert len(found.enabled) == STEPS
    assert all((velocity > 0) == enabled for velocity, enabled in zip(found.velocities, found.enabled, strict=True))
    return "".join("x" if enabled else "-" for enabled in found.enabled)


@pytest.fixture
def track(tmp_path):
    file = tmp_path / "Träck.wav"
    soundfile.write(file, make_track(142), RATE)
    return file


def test_analysis(track):
    result = analysis.analyze(str(track))
    assert result.tempo_bpm == 142
    assert result.tempo_steadiness > 0.8
    assert result.first_downbeat_seconds == pytest.approx(LEAD, abs=0.03)
    assert (result.keys[0].key.root, result.keys[0].key.mode) == ("F#", "minor")
    assert [(chord.name, chord.beats) for chord in result.chords[:4]] == [("F#m", 4), ("D", 4), ("A", 4), ("E", 4)]
    assert result.chords[1].start_beat == 4
    assert [steps_of(result, lane) for lane in ("kick", "snare", "closed_hat")] == [KICK, SNARE, HAT]
    assert result.groove.swing_percent == 50
    assert not result.separated


def test_swing_and_uneven_tempo(tmp_path):
    file = tmp_path / "swing.wav"
    soundfile.write(file, make_track(92.5, SWUNG_HAT, swing=62), RATE)
    result = analysis.analyze(str(file))
    assert result.tempo_bpm == pytest.approx(92.5, abs=0.05)
    assert result.groove.swing_percent == pytest.approx(62, abs=1.5)
    # The even hats show the swing, so no step should be early or late as well.
    assert all(abs(offset) <= 15 for lane in result.groove.lanes for offset in lane.micro_offsets_ticks)


def test_unusable_files(tmp_path):
    def error_of(audio: np.ndarray | None) -> str:
        file = tmp_path / "file.wav"
        if audio is not None:
            soundfile.write(file, audio, RATE)
        with pytest.raises(BackendError) as error:
            analysis.analyze(str(file))
        return error.value.code

    assert error_of(None) == "file_not_found"
    (tmp_path / "file.wav").write_text("not audio")
    assert error_of(None) == "unreadable_file"
    assert error_of(np.zeros(RATE)) == "wrong_length"
    assert error_of(np.zeros(10 * RATE)) == "silent_file"
    assert error_of(0.1 * np.sin(np.arange(10 * RATE) * 0.05)) == "no_rhythm"


def test_api(track):
    client = TestClient(create_app(), base_url="http://127.0.0.1", headers={"X-AI-DAW": "1"})
    request = {"schema": "ai-daw.analysis-request", "version": 1, "path": str(track)}
    body = client.post("/v1/analyses", json=request).json()
    assert (body["schema"], body["version"], body["tempo_bpm"]) == ("ai-daw.analysis", 1, 142)
    assert body["groove"]["schema"] == "ai-daw.step-pattern"

    response = client.post("/v1/analyses", json=request | {"path": str(track) + "x"})
    assert (response.status_code, response.json()["code"]) == (404, "file_not_found")
    assert client.post("/v1/analyses", json=request | {"path": ""}).status_code == 422


def test_separation(track, monkeypatch):
    def fake_demucs(command, **_):
        assert command[-2:] == ["--", str(track)]
        folder = analysis.Path(command[command.index("-o") + 1]) / separation.MODEL
        folder.mkdir()
        audio, _ = soundfile.read(track)
        for stem, gain in (("drums", 1.0), ("bass", 0.0), ("other", 1.0), ("vocals", 1.0)):
            soundfile.write(folder / f"{stem}.wav", np.column_stack([gain * audio] * 2), RATE)

    monkeypatch.setattr(separation, "is_available", lambda: True)
    monkeypatch.setattr(separation.subprocess, "run", fake_demucs)
    result = analysis.analyze(str(track))
    assert result.separated and result.tempo_bpm == 142
    assert steps_of(result, "snare") == SNARE

    def failing_demucs(command, **_):
        raise subprocess.CalledProcessError(1, command)

    monkeypatch.setattr(separation.subprocess, "run", failing_demucs)
    with pytest.raises(BackendError, match="could not separate"):
        analysis.analyze(str(track))
