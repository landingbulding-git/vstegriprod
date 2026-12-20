"""Local HTTP API the plugin talks to (http://127.0.0.1:7861)."""
import json
import logging
import random
import time
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime
from typing import Literal

from fastapi import FastAPI, HTTPException
from pydantic import BaseModel, Field

from . import postprocess, stability
from .config import settings
from .recipe import make_recipe

log = logging.getLogger(__name__)

app = FastAPI(title="PromptSampler engine")

# Longest one-shot we ask for; loops are limited by bars instead.
MAX_ONESHOT_SECONDS = 30.0


class GenerateRequest(BaseModel):
    prompt: str = Field(min_length=1, max_length=500)
    mode: Literal["auto", "loop", "oneshot"] = "auto"
    host_bpm: float | None = None
    bars: int | None = None
    variations: int = Field(1, ge=1, le=4)
    quality: str | None = None  # ignored; sent by older plugin builds


@app.get("/health")
def health() -> dict:
    return {
        "status": "ok",
        "stability_key": bool(settings.stability_api_key),
        "claude_model": settings.claude_model,
        "output_dir": str(settings.output_dir),
    }


@app.post("/generate")
def generate(req: GenerateRequest) -> dict:
    started = time.time()
    recipe, source = make_recipe(req.prompt, req.mode, req.host_bpm, req.bars, MAX_ONESHOT_SECONDS)
    log.info("Recipe (%s): %s", source, recipe.model_dump())

    if recipe.kind == "loop":
        length = recipe.bars * 240.0 / recipe.bpm  # 4/4 bars
        request_seconds = length + 0.5               # spare audio to start on the first transient
    else:
        length = min(recipe.seconds, MAX_ONESHOT_SECONDS)
        request_seconds = length + 0.5

    seeds = [random.randint(1, 4_294_967_294) for _ in range(req.variations)]
    try:
        with ThreadPoolExecutor(max_workers=req.variations) as pool:
            results = list(pool.map(
                lambda s: stability.generate(recipe.model_prompt, request_seconds, s), seeds))
    except stability.StabilityError as e:
        log.error("%s", e)
        raise HTTPException(status_code=502, detail=str(e)) from e
    except Exception as e:
        log.exception("Generation failed")
        raise HTTPException(status_code=500, detail=f"Generation failed: {e}") from e

    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    items = []
    for i, ((audio, sr), seed) in enumerate(zip(results, seeds)):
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
                         "recipe_source": source})
        log.info("Saved %s", path)

    return {"recipe": recipe.model_dump(), "recipe_source": source, "items": items,
            "elapsed": round(time.time() - started, 1)}


def _append_history(entry: dict) -> None:
    settings.output_dir.mkdir(parents=True, exist_ok=True)
    with open(settings.output_dir / "history.jsonl", "a", encoding="utf-8") as f:
        f.write(json.dumps(entry) + "\n")
