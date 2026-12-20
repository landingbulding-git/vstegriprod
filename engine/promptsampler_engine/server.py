"""Local HTTP API the plugin talks to (http://127.0.0.1:7861)."""
import json
import logging
import random
import threading
import time
from datetime import datetime
from typing import Literal

from fastapi import FastAPI, HTTPException
from pydantic import BaseModel, Field

from . import postprocess
from .config import settings
from .generator import MAX_SECONDS, Generator
from .recipe import make_recipe

log = logging.getLogger(__name__)

app = FastAPI(title="PromptSampler engine")
generator = Generator()


class GenerateRequest(BaseModel):
    prompt: str = Field(min_length=1, max_length=500)
    mode: Literal["auto", "loop", "oneshot"] = "auto"
    host_bpm: float | None = None
    bars: int | None = None
    variations: int = Field(1, ge=1, le=4)
    quality: Literal["fast", "hq"] = "fast"


@app.on_event("startup")
def _preload() -> None:
    def load():
        try:
            generator.preload("fast")
        except Exception:
            log.exception("Could not load the audio model")

    threading.Thread(target=load, daemon=True).start()


@app.get("/health")
def health() -> dict:
    return {"status": "ok", "model_loaded": generator.loaded, "device": generator.device,
            "output_dir": str(settings.output_dir)}


def _fit_loop(bpm: float, bars: int, max_seconds: float) -> tuple[int, float]:
    """Halve the bar count until the loop fits in what the model can generate."""
    while bars > 1 and bars * 240.0 / bpm > max_seconds:
        bars //= 2
    return bars, bars * 240.0 / bpm


@app.post("/generate")
def generate(req: GenerateRequest) -> dict:
    started = time.time()
    max_seconds = MAX_SECONDS[req.quality] - 0.5  # leave room to trim to the first transient
    recipe, source = make_recipe(req.prompt, req.mode, req.host_bpm, req.bars, max_seconds)
    log.info("Recipe (%s): %s", source, recipe.model_dump())

    if recipe.kind == "loop":
        bars, length = _fit_loop(recipe.bpm, recipe.bars, max_seconds)
        if bars != recipe.bars:
            log.info("Shortened loop from %d to %d bars to fit the model", recipe.bars, bars)
        recipe.bars = bars
        gen_seconds = min(length + 0.5, MAX_SECONDS[req.quality])
    else:
        length = min(recipe.seconds, max_seconds)
        gen_seconds = min(length + 1.0, MAX_SECONDS[req.quality])

    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    items = []
    for i in range(req.variations):
        seed = random.randint(0, 2**31 - 1)
        try:
            audio, sr = generator.generate(recipe.model_prompt, gen_seconds, req.quality, seed,
                                           negative_prompt="vocals, speech, low quality, distorted noise")
        except Exception as e:
            log.exception("Generation failed")
            raise HTTPException(status_code=500, detail=f"Audio generation failed: {e}") from e

        note = None
        if recipe.kind == "loop":
            audio = postprocess.finish_loop(audio, sr, length)
            fname = f"{recipe.name}_{round(recipe.bpm)}bpm_{recipe.bars}bar"
        else:
            audio = postprocess.finish_oneshot(audio, sr, length)
            note = postprocess.detect_note(audio, sr)
            fname = recipe.name + (f"_{note.replace('#', 's')}" if note else "")
        fname += f"_{stamp}" + (f"_v{i + 1}" if req.variations > 1 else "") + ".wav"
        path = settings.output_dir / fname
        postprocess.write_wav(path, audio, sr)

        item = {"path": str(path), "name": fname, "seconds": round(audio.shape[1] / sr, 3),
                "kind": recipe.kind, "bpm": recipe.bpm, "bars": recipe.bars, "note": note, "seed": seed}
        items.append(item)
        _append_history({**item, "prompt": req.prompt, "model_prompt": recipe.model_prompt,
                         "quality": req.quality, "recipe_source": source})
        log.info("Saved %s", path)

    return {"recipe": recipe.model_dump(), "recipe_source": source, "items": items,
            "elapsed": round(time.time() - started, 1)}


def _append_history(entry: dict) -> None:
    settings.output_dir.mkdir(parents=True, exist_ok=True)
    with open(settings.output_dir / "history.jsonl", "a", encoding="utf-8") as f:
        f.write(json.dumps(entry) + "\n")
