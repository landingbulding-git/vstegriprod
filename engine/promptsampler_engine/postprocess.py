"""Turns raw model output into a clean, DAW-ready sample."""
import logging
from pathlib import Path

import numpy as np
import soundfile as sf

log = logging.getLogger(__name__)


def _db(x: float) -> float:
    return 10 ** (x / 20)


def _envelope(audio: np.ndarray) -> np.ndarray:
    return np.max(np.abs(audio), axis=0)


def _fade(audio: np.ndarray, sr: int, fade_in_ms: float, fade_out_ms: float) -> np.ndarray:
    audio = audio.copy()
    n_in = min(int(sr * fade_in_ms / 1000), audio.shape[1])
    n_out = min(int(sr * fade_out_ms / 1000), audio.shape[1])
    if n_in:
        audio[:, :n_in] *= np.linspace(0.0, 1.0, n_in, dtype=audio.dtype)
    if n_out:
        audio[:, -n_out:] *= np.linspace(1.0, 0.0, n_out, dtype=audio.dtype)
    return audio


def normalize(audio: np.ndarray, peak_db: float = -1.0) -> np.ndarray:
    peak = float(np.max(np.abs(audio))) if audio.size else 0.0
    if peak < 1e-6:
        return audio
    return audio * (_db(peak_db) / peak)


def _first_onset(audio: np.ndarray, threshold_db: float, limit: int) -> int:
    env = _envelope(audio[:, :limit])
    peak = float(np.max(_envelope(audio))) or 1.0
    above = np.nonzero(env > peak * _db(threshold_db))[0]
    return int(above[0]) if above.size else 0


def finish_oneshot(audio: np.ndarray, sr: int, max_seconds: float) -> np.ndarray:
    # Cut silence before the hit so it triggers exactly on the grid.
    start = max(0, _first_onset(audio, -40, audio.shape[1]) - int(0.002 * sr))
    audio = audio[:, start:]
    # Cut the silent tail, keeping a little room for the decay.
    env = _envelope(audio)
    peak = float(np.max(env)) or 1.0
    loud = np.nonzero(env > peak * _db(-60))[0]
    end = int(loud[-1]) + int(0.05 * sr) if loud.size else audio.shape[1]
    end = min(end, audio.shape[1], int(max_seconds * sr))
    audio = audio[:, :end]
    return normalize(_fade(audio, sr, 0.5, 20))


def finish_loop(audio: np.ndarray, sr: int, loop_seconds: float) -> np.ndarray:
    n = int(round(loop_seconds * sr))
    # Start on the first transient if there is spare audio to do so.
    spare = audio.shape[1] - n
    start = 0
    if spare > 0:
        start = min(_first_onset(audio, -30, min(int(0.3 * sr), audio.shape[1])), spare)
    audio = audio[:, start:start + n]
    if audio.shape[1] < n:
        audio = np.pad(audio, ((0, 0), (0, n - audio.shape[1])))
    # Tiny fades stop clicks at the loop point without audibly changing the groove.
    return normalize(_fade(audio, sr, 2, 4))


def detect_note(audio: np.ndarray, sr: int) -> str | None:
    """Root note of a tonal one-shot, e.g. 'C#4', or None for noisy/percussive sounds."""
    try:
        import librosa

        mono = np.mean(audio, axis=0)[: int(sr * 1.5)]
        if mono.size < sr // 10:
            return None
        # A lower sample rate keeps pitch tracking fast; C2-C7 covers practical root notes.
        mono = librosa.resample(mono, orig_sr=sr, target_sr=16000)
        f0, voiced, _ = librosa.pyin(mono, fmin=librosa.note_to_hz("C2"),
                                     fmax=librosa.note_to_hz("C7"), sr=16000, frame_length=1024)
        if voiced is None or np.mean(voiced) < 0.3:
            return None
        hz = float(np.nanmedian(f0[voiced]))
        return librosa.hz_to_note(hz, unicode=False)
    except Exception as e:  # pitch detection is a nice-to-have
        log.warning("Pitch detection failed: %s", e)
        return None


def write_wav(path: Path, audio: np.ndarray, sr: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    sf.write(str(path), np.clip(audio.T, -1.0, 1.0), sr, subtype="PCM_24")
