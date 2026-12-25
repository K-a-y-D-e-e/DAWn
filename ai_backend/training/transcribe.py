"""Finds the drum notes in audio loops with a known tempo, for the WaivOps datasets.

    python -m ai_backend.training.transcribe LOOPS_FOLDER LABELS_FOLDER OUTPUT.npz

These loops come as audio, and their labels only say which drums are heard somewhere. A small
network listens to the moment of each 1/16 step. It learns from mixes of random synthetic drum
kits, whose notes are known.
"""

import argparse
import json
import multiprocessing
import os
from pathlib import Path

import jax
import jax.numpy as jnp
import numpy as np
import optax
import scipy.signal
import soundfile

SAMPLE_RATE = 44100
HOP, WINDOW = 128, 1024
BAND_EDGES = np.r_[25, 60, 100, 150, np.geomspace(220, 18000, 17)]
MOMENTS = (-0.020, -0.012, 0.004, 0.010, 0.018, 0.030, 0.045, 0.065, 0.09, 0.12)  # seconds from the step
LANES = 4
KICK, SNARE, CLOSED_HAT, OPEN_HAT = range(LANES)

# The label numbers of WaivOps. Loops with other sounds, such as effects and 808s, are left out.
LANE_OF = {36: KICK, 37: SNARE, 38: SNARE, 39: SNARE, 40: SNARE, 42: CLOSED_HAT, 44: CLOSED_HAT, 46: OPEN_HAT}

# How sure the network must be, in log odds. Real snares are confused with hats more than synthetic ones.
THRESHOLDS = np.array([0, 3, 0, 0])

TRAINING_MIXES, STEPS_IN_MIX = 9000, 32
LOOP_BARS = 8

_frequencies = np.fft.rfftfreq(WINDOW, 1 / SAMPLE_RATE)
_bands = np.array(
    [(_frequencies >= low) & (_frequencies < high) for low, high in zip(BAND_EDGES[:-1], BAND_EDGES[1:], strict=True)],
    np.float32,
)
_bands /= _bands.sum(axis=1, keepdims=True).clip(1)


def hear(audio: np.ndarray, tempo: float, steps: int, lanes: list[bool]) -> np.ndarray:
    """What the network gets for each step: the levels around it, and which drums the loop has."""
    step_length = 60 / tempo / 4
    audio = np.pad(audio, (WINDOW, WINDOW + int(0.3 * SAMPLE_RATE)))
    audio = (audio / (np.abs(audio).max() + 1e-6)).astype(np.float32)
    spectrum = scipy.signal.stft(
        audio, SAMPLE_RATE, nperseg=WINDOW, noverlap=WINDOW - HOP, boundary=None, padded=False
    )[2]
    levels = 20 * np.log10(np.sqrt(_bands @ np.abs(spectrum) ** 2) + 1e-6)

    seconds = np.arange(steps)[:, None] * step_length + np.array(MOMENTS)
    frames = np.round((seconds * SAMPLE_RATE + WINDOW / 2) / HOP).astype(int).clip(0, levels.shape[1] - 1)
    around = levels[:, frames].transpose(1, 2, 0)  # step, moment, band
    loudest = np.quantile(levels, 0.995, axis=1)
    rise = around[:, 3:7].max(axis=1) - around[:, :2].max(axis=1)
    return np.concatenate(
        [
            ((around - loudest) / 20).clip(-4, 1).reshape(steps, -1),
            (rise / 20).clip(-2, 3),
            np.tile(((loudest - loudest.max()) / 20).clip(-4, 0), (steps, 1)),
            np.tile(np.array(lanes, np.float32), (steps, 1)),
        ],
        axis=1,
    ).astype(np.float32)


def _between(rng: np.random.Generator, low: float, high: float) -> float:
    return float(np.exp(rng.uniform(np.log(low), np.log(high))))


def _noise(rng: np.random.Generator, length: int, low: float, high: float) -> np.ndarray:
    band = scipy.signal.butter(2, [max(20, low), min(20000, high)], "band", fs=SAMPLE_RATE, output="sos")
    noise = scipy.signal.sosfilt(band, rng.standard_normal(length))
    return noise / (np.abs(noise).max() + 1e-9)


def synthesize(lane: int, rng: np.random.Generator) -> np.ndarray:
    """A random drum sound."""
    length = SAMPLE_RATE // 2
    time = np.arange(length) / SAMPLE_RATE

    def decay(seconds: float) -> np.ndarray:
        return np.exp(-time / seconds) * np.minimum(1, time / 0.0005)

    if lane == KICK:
        fall = _between(rng, 0.004, 0.05)
        phase = _between(rng, 38, 75) * time + _between(rng, 20, 400) * fall * (1 - np.exp(-time / fall))
        click = _noise(rng, length, _between(rng, 800, 4000), 12000) * decay(_between(rng, 0.002, 0.015))
        sound = np.sin(2 * np.pi * phase) * decay(_between(rng, 0.05, 0.35)) + rng.uniform(0, 0.5) * click
        sound = np.tanh(sound * _between(rng, 0.7, 5))
    elif lane == SNARE:
        kind = rng.integers(4)
        if kind == 0:  # snare
            body = np.sin(2 * np.pi * _between(rng, 150, 330) * time) * decay(_between(rng, 0.02, 0.12))
            wires = _noise(rng, length, _between(rng, 300, 2500), _between(rng, 6000, 18000))
            sound = rng.uniform(0.2, 1) * body + _between(rng, 0.3, 1.5) * wires * decay(_between(rng, 0.03, 0.18))
        elif kind == 1:  # clap
            hands = _noise(rng, length, _between(rng, 500, 1500), _between(rng, 3000, 15000))
            starts = [int(i * _between(rng, 0.006, 0.013) * SAMPLE_RATE) for i in range(rng.integers(1, 5))]
            sound = np.sum([np.pad(hands * decay(0.006), (start, 0))[:length] for start in starts], axis=0)
            sound = sound + np.pad(hands * decay(_between(rng, 0.03, 0.2)), (starts[-1], 0))[:length]
        elif kind == 2:  # rimshot
            tone = np.sin(2 * np.pi * _between(rng, 350, 1900) * time) * decay(_between(rng, 0.008, 0.04))
            snap = _noise(rng, length, _between(rng, 700, 3000), _between(rng, 5000, 14000))
            sound = tone + rng.uniform(0, 0.8) * snap * decay(_between(rng, 0.004, 0.03))
        else:
            noise = _noise(rng, length, _between(rng, 150, 1500), _between(rng, 5000, 18000))
            sound = noise * decay(_between(rng, 0.04, 0.25))
        sound = np.tanh(sound * _between(rng, 0.7, 3))
    else:
        low = _between(rng, 3500, 9500)
        sound = _noise(rng, length, low, 20000)
        if rng.random() < 0.5:  # metallic, as from a drum machine
            base = _between(rng, 300, 900)
            metal = np.sum(
                [np.sign(np.sin(2 * np.pi * base * r * time)) for r in (2, 3, 4.16, 5.43, 6.79, 8.21)], axis=0
            )
            high_pass = scipy.signal.butter(3, low, "high", fs=SAMPLE_RATE, output="sos")
            sound = sound * rng.uniform(0.2, 1) + 0.4 * scipy.signal.sosfilt(high_pass, metal)
        sound = sound * decay(_between(rng, 0.008, 0.05) if lane == CLOSED_HAT else _between(rng, 0.09, 0.45))

    if rng.random() < 0.35:  # reverb
        room = rng.standard_normal(4000) * np.exp(-np.arange(4000) / _between(rng, 500, 2500))
        sound = sound + rng.uniform(0.05, 0.35) * 0.05 * np.convolve(sound, room)[:length]
    sound = sound * np.minimum(1, (length - np.arange(length)) / 800)
    return (sound / np.abs(sound).max()).astype(np.float32)


def make_mix(seed: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """A random loop: what the network hears, the loudness of each hit, and which drums it has."""
    rng = np.random.default_rng(seed)
    kit: dict[int, list[np.ndarray]] = {}
    for lane, chance, layers in ((OPEN_HAT, 0.4, 1), (KICK, 0.85, 1), (SNARE, 0.85, 3), (CLOSED_HAT, 0.85, 2)):
        if rng.random() < chance or (lane == CLOSED_HAT and not kit):
            kit[lane] = [synthesize(lane, rng) for _ in range(rng.integers(1, layers + 1))]

    tempo = rng.uniform(105, 182)
    step_length = 60 / tempo / 4 * SAMPLE_RATE
    audio = np.zeros(int(STEPS_IN_MIX * step_length) + SAMPLE_RATE, np.float32)
    loudness = np.zeros((STEPS_IN_MIX, LANES), np.float32)
    busiest = {KICK: 0.4, SNARE: 0.35, CLOSED_HAT: 0.9, OPEN_HAT: 0.25}

    for lane, sounds in kit.items():
        density = rng.uniform(0.05, busiest[lane])
        level = rng.uniform(0.5, 1) if lane == KICK else _between(rng, 0.25, 1)
        level *= 0.6 if lane in (CLOSED_HAT, OPEN_HAT) else 1
        is_even = rng.random() < 0.4
        for step in np.flatnonzero(rng.random(STEPS_IN_MIX) < density):
            if lane == CLOSED_HAT and loudness[step, OPEN_HAT] > 0:
                continue
            hit = 1.0 if is_even else float(rng.choice([1, 1, 0.8, 0.6, 0.4, 0.25]))
            loudness[step, lane] = hit
            layered = len(sounds) > 1 and rng.random() < 0.4
            for sound in sounds if layered else [sounds[rng.integers(len(sounds))]]:
                start = int(step * step_length)
                audio[start : start + len(sound)] += level * hit * sound[: len(audio) - start]

    audio += 1e-4 * rng.standard_normal(len(audio)).astype(np.float32)
    if rng.random() < 0.7:
        audio = np.tanh(audio * rng.uniform(0.4, 2))
    lanes = [lane in kit for lane in range(LANES)]
    return hear(audio, tempo, STEPS_IN_MIX, lanes), loudness, np.tile(lanes, (STEPS_IN_MIX, 1))


def _network(weights, heard, key=None):
    for i, (matrix, bias) in enumerate(weights):
        heard = heard @ matrix + bias
        if i < len(weights) - 1:
            heard = jax.nn.relu(heard)
            if key is not None:
                heard *= jax.random.bernoulli(jax.random.fold_in(key, i), 0.8, heard.shape) / 0.8
    return heard[:, :LANES], jax.nn.sigmoid(heard[:, LANES:])


class NoteFinder:
    def __init__(self, epochs: int = 12, batch: int = 512) -> None:
        # New processes and not copies of this one, whose JAX threads a copy would lack. One thread for each.
        os.environ.setdefault("OMP_NUM_THREADS", "1")
        os.environ.setdefault("OPENBLAS_NUM_THREADS", "1")
        with multiprocessing.get_context("spawn").Pool() as pool:
            mixes = pool.map(make_mix, range(TRAINING_MIXES), chunksize=50)
        print("training mixes are ready", flush=True)
        heard, loudness, lanes = (np.concatenate(part) for part in zip(*mixes, strict=True))
        self._mean, self._spread = heard.mean(axis=0), heard.std(axis=0) + 0.05
        heard = (heard - self._mean) / self._spread
        test = 500 * STEPS_IN_MIX

        rng = np.random.default_rng(0)
        sizes = [heard.shape[1], 256, 256, 2 * LANES]
        weights = [
            (
                (rng.standard_normal((a, b)) * np.sqrt(2 / a) * (0.1 if b == sizes[-1] else 1)).astype(np.float32),
                np.zeros(b, np.float32),
            )
            for a, b in zip(sizes[:-1], sizes[1:], strict=True)
        ]
        steps = epochs * ((len(heard) - test) // batch)
        optimizer = optax.adamw(optax.cosine_decay_schedule(1.5e-3, steps), weight_decay=1e-3)
        state = optimizer.init(weights)

        def loss(weights, heard, loudness, lanes, key):
            sure, level = _network(weights, heard, key)
            hits = (loudness > 0).astype(jnp.float32)
            wrong = optax.sigmoid_binary_cross_entropy(sure, hits) + 2 * hits * (level - loudness) ** 2
            return (wrong * lanes).mean()

        @jax.jit
        def update(weights, state, *batch):
            changes, state = optimizer.update(jax.grad(loss)(weights, *batch), state, weights)
            return optax.apply_updates(weights, changes), state

        key = jax.random.PRNGKey(0)
        for _ in range(steps):
            chosen = rng.integers(test, len(heard), batch)
            key, dropout = jax.random.split(key)
            weights, state = update(weights, state, heard[chosen], loudness[chosen], lanes[chosen], dropout)

        self._weights = [(np.asarray(matrix), np.asarray(bias)) for matrix, bias in weights]
        found = (np.asarray(_network(weights, heard[:test])[0]) > 0) & lanes[:test]
        real = loudness[:test] > 0
        self.precision = (found & real).sum(axis=0) / found.sum(axis=0)
        self.recall = (found & real).sum(axis=0) / real.sum(axis=0)

    def find(self, audio: np.ndarray, tempo: float, steps: int, lanes: list[bool]) -> np.ndarray:
        """The loudness (0-1) of each hit, by step and drum."""
        heard = (hear(audio, tempo, steps, lanes) - self._mean) / self._spread
        sure, level = (np.asarray(part) for part in _network(self._weights, heard))
        return np.where((sure > THRESHOLDS) & np.array(lanes), level.clip(0.02, 1), 0)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("loops", type=Path)
    parser.add_argument("labels", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    finder = NoteFinder()
    print("on synthetic kits, for kick, snare, closed hat and open hat:")
    print("precision", finder.precision.round(3), "recall", finder.recall.round(3))

    loudness, tempos, names = [], [], []
    for file in sorted(options.loops.iterdir()):
        if file.suffix not in (".wav", ".flac"):
            continue
        label = next(iter(json.loads((options.labels / f"{file.stem}.json").read_text()).values()))
        drums = {LANE_OF.get(note) for note in label["pitch"]}
        if None in drums or not {KICK, SNARE, CLOSED_HAT} <= drums:
            continue
        audio, _ = soundfile.read(file, dtype="float32", always_2d=True)
        lanes = [lane in drums for lane in range(LANES)]
        found = finder.find(audio.mean(axis=1), label["tempo"], 16 * LOOP_BARS, lanes)
        loudness.append(found.reshape(LOOP_BARS, 16, LANES))
        tempos.append(label["tempo"])
        names.append(file.stem)

    np.savez_compressed(options.output, loudness=np.array(loudness, np.float16), tempos=tempos, names=names)
    print(f"{len(names)} loops")


if __name__ == "__main__":
    main()
