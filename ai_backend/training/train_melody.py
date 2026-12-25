"""Trains the melody model: `python -m ai_backend.training.train_melody MELODIES.npz OUTPUT.npz`."""

import argparse
import time
from pathlib import Path

import jax
import jax.numpy as jnp
import numpy as np
import optax

from ai_backend import melody_model as model
from ai_backend.drum_model import advance

BATCH = 128


def load(file: Path) -> dict[str, dict[str, np.ndarray]]:
    """The output of melody_data.py. A piece is never in more than one part."""
    with np.load(file) as data:
        examples = {
            "tokens": data["tokens"].astype(np.int32),
            "bass": data["bass"].astype(np.int32),
            "mode": data["mode"].astype(np.int32),
        }
        split = data["split"]
    examples["notes"] = (examples["tokens"] >= model.FIRST_NOTE).sum(axis=1).astype(np.float32)
    parts = {"test": split == 0, "validation": split == 1, "train": split > 1}
    return {part: {name: values[chosen] for name, values in examples.items()} for part, chosen in parts.items()}


def losses(weights, batch, dropout_key=None):
    """How surprised the model is by each melody, in nats."""
    tokens = batch["tokens"]
    count = len(tokens)
    before = jnp.concatenate([jnp.zeros((count, 32), tokens.dtype), tokens], axis=1)

    def step(state, number):
        memory = model.remembered(weights, before[:, number + 31], before[:, number + 16], before[:, number], xp=jnp)
        bar = number // model.BAR_STEPS
        bass, following = batch["bass"][:, bar], batch["bass"][:, (bar + 1) % model.BARS]
        inputs = model.step_inputs(memory, number, bass, following, batch["mode"], batch["notes"], xp=jnp)
        state = advance(weights, state, inputs, xp=jnp)
        seen = state
        if dropout_key is not None:
            seen *= jax.random.bernoulli(jax.random.fold_in(dropout_key, number), 0.6, state.shape) / 0.6
        chances = jax.nn.log_softmax(model.token_scores(weights, seen, memory, xp=jnp))
        return state, -jnp.take_along_axis(chances, tokens[:, number, None], axis=1)[:, 0]

    _, surprise = jax.lax.scan(step, jnp.zeros((count, weights["update_bias"].shape[0])), jnp.arange(model.STEPS))
    return surprise.sum(axis=0)


def train(data: dict[str, dict[str, np.ndarray]], size: int, epochs: int) -> dict[str, np.ndarray]:
    rng = np.random.default_rng(0)
    weights = model.initial_weights(rng, size)
    training = data["train"]
    count = len(training["tokens"])
    optimizer = optax.chain(
        optax.clip_by_global_norm(1.0),
        optax.adamw(optax.cosine_decay_schedule(3e-3, epochs * (count // BATCH)), weight_decay=1e-2),
    )
    state = optimizer.init(weights)

    @jax.jit
    def update(weights, state, batch, key):
        gradients = jax.grad(lambda weights: losses(weights, batch, key).mean())(weights)
        changes, state = optimizer.update(gradients, state, weights)
        return optax.apply_updates(weights, changes), state

    evaluate = jax.jit(losses)
    best, best_loss = weights, np.inf
    key = jax.random.PRNGKey(0)

    for epoch in range(epochs):
        started = time.time()
        for chosen in np.split(rng.permutation(count)[: count // BATCH * BATCH], count // BATCH):
            key, dropout = jax.random.split(key)
            batch = {name: values[chosen] for name, values in training.items()}
            # Often without the bass, so that the model also learns to do without it.
            hidden = rng.random(BATCH) < 0.15
            batch["bass"] = np.where(hidden[:, None], model.NO_BASS, batch["bass"])
            weights, state = update(weights, state, batch, dropout)

        loss = float(evaluate(weights, data["validation"]).mean())
        if loss < best_loss:
            best, best_loss = weights, loss
        print(f"epoch {epoch + 1}: {loss:.1f}, {time.time() - started:.0f} s", flush=True)

    return {name: np.asarray(values) for name, values in best.items()}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("melodies", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--size", type=int, default=256)
    parser.add_argument("--epochs", type=int, default=15)
    options = parser.parse_args()
    weights = train(load(options.melodies), options.size, options.epochs)
    half = {name: values.astype(np.float16) for name, values in weights.items()}
    np.savez_compressed(options.output, allow_pickle=False, **half)


if __name__ == "__main__":
    main()
