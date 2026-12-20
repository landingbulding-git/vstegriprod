"""Turns a free-text request into a structured generation recipe using Claude."""
import json
import logging
import re
from typing import Literal

import anthropic
from pydantic import BaseModel, Field

from .config import settings

log = logging.getLogger(__name__)


class Recipe(BaseModel):
    kind: Literal["loop", "oneshot"] = Field(
        description="'loop' for rhythmic/musical material meant to repeat, 'oneshot' for single hits and effects."
    )
    model_prompt: str = Field(
        description="Prompt for Stable Audio 3.0: a descriptive sentence starting with a TrackType tag, "
        "naming the source, playing/trigger, character and production; loops include '<n> BPM'."
    )
    bpm: float = Field(description="Tempo for loops; 0 for one-shots.")
    bars: int = Field(description="Loop length in 4/4 bars (1, 2, 4 or 8); 0 for one-shots.")
    seconds: float = Field(description="Length of a one-shot in seconds; 0 for loops.")
    name: str = Field(description="Short snake_case file name, 2-4 words, no BPM or key.")


SYSTEM_PROMPT = """You turn a music producer's description of a sample into a recipe for \
Stability AI's Stable Audio 3.0 text-to-audio model. The result is a sample to use in a DAW: \
a loop or a one-shot.

How to write model_prompt for Stable Audio 3.0:
- Start with a tag: "TrackType: Instrument" for a loop of one instrument or a drum/percussion \
loop, "TrackType: Music" for a loop of several instruments together, "TrackType: SFX" for \
one-shots, hits, risers, impacts, foley and transitions.
- Then one or two descriptive sentences. For instruments and loops: genre or style reference, \
the instruments and how they are played, mood, and production character (e.g. "dusty", "tape \
saturated", "dry", "wide stereo"). For loops also say it is a seamless loop and include the tempo \
as "<n> BPM".
- For one-shots and effects: the source (object, instrument or synth), the action and how long \
it rings or decays (e.g. "single hit, fast decay"), and the mic/room/processing character. Ask \
for a single sound, not a sequence.
- Keep it under about 60 words, instrumental only, no intelligible vocals.

Example: "TrackType: Instrument, a dirty lo-fi hip hop drum loop with dusty boom bap kick and \
snare, swung hi-hats and heavy vinyl crackle, warm tape saturation, seamless loop, 92 BPM"

Rules:
- kind: use the plugin's mode if it is "loop" or "oneshot". If it is "auto", decide from the words: \
beats, grooves, drum patterns, basslines, chord progressions and arps are loops; hits, kicks, \
snares, stabs, bells, impacts, risers, whooshes and FX are one-shots.
- bpm: a tempo written in the request wins; otherwise use the host tempo; otherwise 120. 0 for one-shots.
- bars: use the requested bars if given (non-zero); otherwise 4 for drum loops and 2 for melodic \
loops. 0 for one-shots.
- seconds (one-shots only): long enough for the natural tail: about 0.5-1.5 s for drum hits, 2-4 s \
for bells, plucks and stabs, 4-10 s for risers, impacts and atmospheres. Never more than the \
maximum length given.
- name: a short snake_case file name describing the sound."""


_client: anthropic.Anthropic | None = None


def _get_client() -> anthropic.Anthropic:
    global _client
    if _client is None:
        _client = anthropic.Anthropic()
    return _client


def make_recipe(prompt: str, mode: str, host_bpm: float | None, bars: int | None,
                max_seconds: float) -> tuple[Recipe, str]:
    """Returns the recipe and where it came from ('claude' or 'fallback')."""
    request = {
        "request": prompt,
        "mode": mode,
        "host_bpm": host_bpm or 0,
        "requested_bars": bars or 0,
        "max_length_seconds": max_seconds,
    }
    try:
        response = _get_client().messages.parse(
            model=settings.claude_model,
            max_tokens=4000,
            system=SYSTEM_PROMPT,
            messages=[{"role": "user", "content": json.dumps(request)}],
            output_format=Recipe,
        )
        if response.stop_reason == "refusal" or response.parsed_output is None:
            log.warning("Claude returned no recipe (stop_reason=%s); using fallback", response.stop_reason)
        else:
            return _enforce(response.parsed_output, mode, host_bpm, bars), "claude"
    except anthropic.AuthenticationError:
        log.error("Claude API key missing or invalid (set ANTHROPIC_API_KEY in engine/.env); using fallback")
    except anthropic.APIConnectionError:
        log.error("Could not reach the Claude API; using fallback")
    except anthropic.APIError as e:
        log.error("Claude API error: %s; using fallback", e)
    except Exception as e:  # e.g. no credentials configured at all
        log.error("Could not get a recipe from Claude (%s); using fallback", e)
    return _enforce(fallback_recipe(prompt, mode, host_bpm), mode, host_bpm, bars), "fallback"


def _enforce(r: Recipe, mode: str, host_bpm: float | None, bars: int | None) -> Recipe:
    """Explicit plugin settings always win over what the model chose."""
    if mode in ("loop", "oneshot"):
        r.kind = mode
    if r.kind == "loop":
        if bars:
            r.bars = bars
        if r.bars not in (1, 2, 4, 8):
            r.bars = 4
        if not r.bpm or r.bpm < 40 or r.bpm > 250:
            r.bpm = host_bpm or 120.0
        if "bpm" not in r.model_prompt.lower():
            r.model_prompt += f", {round(r.bpm)} BPM"
    else:
        r.bpm, r.bars = 0, 0
        if r.seconds <= 0:
            r.seconds = 2.0
    r.name = re.sub(r"[^a-z0-9_]+", "_", r.name.lower()).strip("_")[:40] or "sample"
    return r


_LOOP_WORDS = ("loop", "beat", "groove", "pattern", "break", "bassline", "progression", "arp")


def fallback_recipe(prompt: str, mode: str, host_bpm: float | None) -> Recipe:
    """Used when Claude is unavailable: pass the user's words straight to the audio model."""
    text = prompt.lower()
    kind = mode if mode in ("loop", "oneshot") else (
        "loop" if any(w in text for w in _LOOP_WORDS) else "oneshot")
    m = re.search(r"(\d{2,3}(?:\.\d+)?)\s*bpm", text)
    bpm = float(m.group(1)) if m else (host_bpm or 120.0)
    return Recipe(
        kind=kind,
        model_prompt=prompt,
        bpm=bpm if kind == "loop" else 0,
        bars=4 if kind == "loop" else 0,
        seconds=0 if kind == "loop" else 2.0,
        name="_".join(re.findall(r"[a-z]+", text)[:3]) or "sample",
    )
