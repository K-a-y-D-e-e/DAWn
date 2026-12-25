"""Trains the drum model: `python -m ai_backend.training.train GROOVE_FOLDER TRAP.npz OUTPUT.npz`."""

import argparse
import time
from pathlib import Path

import jax
import jax.numpy as jnp
import numpy as np
import optax

from ai_backend import drum_model as model
from ai_backend.training.data import STYLES, Bars, load_all

BATCH = 128


def as_inputs(bars: Bars) -> dict[str, np.ndarray]:
    powers = 2 ** np.arange(model.LANES)
    return {
        "bars": np.concatenate([bars.hits, bars.velocities, bars.offsets], axis=2).astype(np.float32),
        "combinations": (bars.hits @ powers).astype(np.int32),
        "style": bars.styles.astype(np.int32),
        "tempo": bars.tempos.astype(np.float32),
        "density": np.minimum(bars.hits.sum(axis=(1, 2)), model.MAX_DENSITY).astype(np.float32),
    }


def losses(weights, batch, dropout_key=None):
    """How surprised the model is by each bar: by its hits, and by how they are played (in nats)."""
    count = len(batch["style"])
    state = jnp.zeros((count, weights["update_bias"].shape[0]))
    previous = jnp.zeros((count, 3 * model.LANES))
    hit_loss = feel_loss = jnp.zeros(count)
    keys = jax.random.split(dropout_key, model.STEPS) if dropout_key is not None else None

    for step in range(model.STEPS):
        inputs = model.step_inputs(weights, previous, step, batch["style"], batch["tempo"], batch["density"], xp=jnp)
        state = model.advance(weights, state, inputs, xp=jnp)
        seen = state
        if keys is not None:
            seen = state * jax.random.bernoulli(keys[step], 0.7, state.shape) / 0.7

        chances = jax.nn.log_softmax(model.hit_scores(weights, seen))
        hit_loss -= jnp.take_along_axis(chances, batch["combinations"][:, step, None], axis=1)[:, 0]

        previous = batch["bars"][:, step]
        hits, played, late = jnp.split(previous, 3, axis=1)
        velocity, offset, velocity_spread, offset_spread = model.feel(weights, seen, hits, xp=jnp)
        for actual, mean, spread in ((played, velocity, velocity_spread), (late, offset, offset_spread)):
            surprise = 0.5 * ((actual - mean) / jnp.exp(spread)) ** 2 + spread
            feel_loss += (hits * surprise).sum(axis=1)

    return hit_loss, feel_loss


def train(data: dict[str, Bars], size: int, epochs: int, seed: int = 0) -> dict[str, np.ndarray]:
    rng = np.random.default_rng(seed)
    weights = model.initial_weights(rng, len(STYLES), size)
    training, validation = as_inputs(data["train"]), as_inputs(data["validation"])
    count = len(training["style"])
    steps = epochs * (count // BATCH)
    optimizer = optax.chain(
        optax.clip_by_global_norm(1.0), optax.adamw(optax.cosine_decay_schedule(3e-3, steps), weight_decay=1e-3)
    )
    optimizer_state = optimizer.init(weights)

    # Rare styles, hip-hop above all, are shown more often than their share.
    share = np.bincount(training["style"], minlength=len(STYLES))[training["style"]]
    chance = share**-0.5
    chance /= chance.sum()

    @jax.jit
    def update(weights, optimizer_state, batch, key):
        def total(weights):
            hits, feel = losses(weights, batch, key)
            return (hits + 0.3 * feel).mean()

        loss, gradients = jax.value_and_grad(total)(weights)
        changes, optimizer_state = optimizer.update(gradients, optimizer_state, weights)
        return optax.apply_updates(weights, changes), optimizer_state, loss

    evaluate = jax.jit(losses)
    best, best_loss = weights, np.inf
    key = jax.random.PRNGKey(seed)

    for epoch in range(epochs):
        started = time.time()
        for _ in range(count // BATCH):
            chosen = rng.choice(count, BATCH, p=chance)
            key, dropout = jax.random.split(key)
            batch = {name: values[chosen] for name, values in training.items()}
            weights, optimizer_state, _ = update(weights, optimizer_state, batch, dropout)

        hits, feel = evaluate(weights, validation)
        loss = float((hits + 0.3 * feel).mean())
        if loss < best_loss:
            best, best_loss = weights, loss
        print(
            f"epoch {epoch + 1}: hits {float(hits.mean()):.2f}, feel {float(feel.mean()):.2f}, "
            f"{time.time() - started:.0f} s",
            flush=True,
        )

    return {name: np.asarray(values) for name, values in best.items()}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("groove", type=Path, help="folder of the Groove MIDI Dataset")
    parser.add_argument("trap", type=Path, help="output of transcribe.py")
    parser.add_argument("output", type=Path)
    parser.add_argument("--size", type=int, default=192)
    parser.add_argument("--epochs", type=int, default=12)
    options = parser.parse_args()
    weights = train(load_all(options.groove, options.trap), options.size, options.epochs)
    half = {name: values.astype(np.float16) for name, values in weights.items()}
    np.savez_compressed(options.output, allow_pickle=False, styles=np.array(STYLES), **half)


if __name__ == "__main__":
    main()
