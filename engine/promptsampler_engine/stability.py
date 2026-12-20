"""Generates audio with Stability AI's cloud API (Stable Audio 3.0)."""
import io
import logging
import time

import numpy as np
import requests
import soundfile as sf

from .config import settings

log = logging.getLogger(__name__)

API = "https://api.stability.ai"
MAX_SECONDS = 380.0  # API limit for one generation
POLL_INTERVAL = 2.0
TIMEOUT = 600.0


class StabilityError(Exception):
    pass


def _headers() -> dict:
    if not settings.stability_api_key:
        raise StabilityError("STABILITY_API_KEY is not set in engine\\.env")
    return {
        "authorization": f"Bearer {settings.stability_api_key}",
        "accept": "audio/*",
        "stability-client-id": "promptsampler",
    }


def _error_text(r: requests.Response) -> str:
    try:
        body = r.json()
        name = body.get("name", "")
        errors = "; ".join(body.get("errors", []))
        if r.status_code == 401:
            return "Stability API key is missing or invalid"
        if r.status_code == 402 or "credit" in errors.lower():
            return "Not enough Stability credits (top up at platform.stability.ai)"
        if name == "content_moderation":
            return "Stability's content filter blocked this prompt (you were not charged)"
        return f"Stability API error {r.status_code}: {errors or name}"
    except ValueError:
        return f"Stability API error {r.status_code}: {r.text[:200]}"


def generate(prompt: str, seconds: float, seed: int) -> tuple[np.ndarray, int]:
    """Returns float32 audio shaped (channels, samples) and its sample rate."""
    headers = _headers()
    seconds = float(min(max(seconds, 1.0), MAX_SECONDS))
    r = requests.post(
        f"{API}/v2beta/audio/stable-audio/text-to-audio",
        headers=headers,
        files={"none": ""},  # forces multipart/form-data, as the API requires
        data={
            "prompt": prompt,
            "model": settings.stability_model,
            "duration": round(seconds, 2),
            "seed": seed,
            "output_format": "wav",
        },
        timeout=60,
    )
    if r.status_code != 202:
        raise StabilityError(_error_text(r))
    generation_id = r.json()["id"]
    log.info("Stability generation %s started (%.1f s)", generation_id[:12], seconds)

    deadline = time.time() + TIMEOUT
    while time.time() < deadline:
        time.sleep(POLL_INTERVAL)
        result = requests.get(f"{API}/v2beta/audio/results/{generation_id}", headers=headers, timeout=120)
        if result.status_code == 202:
            continue
        if result.status_code != 200:
            raise StabilityError(_error_text(result))
        audio, sr = sf.read(io.BytesIO(result.content), dtype="float32", always_2d=True)
        return audio.T, int(sr)
    raise StabilityError("Stability did not finish within 10 minutes")
