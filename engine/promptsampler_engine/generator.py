"""Runs the Stable Audio Open models on the GPU (or CPU)."""
import logging
import threading

import numpy as np

from .config import settings

log = logging.getLogger(__name__)

# Longest audio each model can produce, in seconds.
MAX_SECONDS = {"fast": 11.0, "hq": 47.0}


class Generator:
    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._loaded_quality: str | None = None
        self._model = None
        self._config = None
        self._torch = None
        self.device = "unloaded"

    def _init_torch(self) -> None:
        if self._torch is not None:
            return
        import torch

        self._torch = torch
        if settings.device == "auto":
            self.device = "cuda" if torch.cuda.is_available() else "cpu"
        else:
            self.device = settings.device
        if self.device == "cuda":
            name = torch.cuda.get_device_name(0)
            mem = torch.cuda.get_device_properties(0).total_memory / 2**30
            log.info("Using GPU: %s (%.1f GB)", name, mem)
        else:
            log.warning("No CUDA GPU found: running on CPU, generation will be slow")

    def _use_half(self) -> bool:
        if settings.half in ("0", "1"):
            return settings.half == "1"
        # Half precision only pays off on GPUs with fast fp16 (RTX 20xx / GTX 16xx and newer).
        if self.device != "cuda":
            return False
        major, _ = self._torch.cuda.get_device_capability(0)
        return major >= 7

    def _load(self, quality: str) -> None:
        if self._loaded_quality == quality:
            return
        self._init_torch()
        torch = self._torch
        from stable_audio_tools import get_pretrained_model

        # A 6 GB card can hold only one model at a time.
        self._model = self._config = None
        self._loaded_quality = None
        if self.device == "cuda":
            torch.cuda.empty_cache()

        repo = settings.model_fast if quality == "fast" else settings.model_hq
        log.info("Loading %s model %s ...", quality, repo)
        model, config = get_pretrained_model(repo)
        model = model.to(self.device).eval().requires_grad_(False)
        if self._use_half():
            model = model.to(torch.float16)
        self._model, self._config = model, config
        self._loaded_quality = quality
        log.info("Model ready (sample rate %s)", config["sample_rate"])

    def preload(self, quality: str = "fast") -> None:
        with self._lock:
            self._load(quality)

    @property
    def loaded(self) -> str | None:
        return self._loaded_quality

    def generate(self, prompt: str, seconds: float, quality: str, seed: int,
                 negative_prompt: str | None = None) -> tuple[np.ndarray, int]:
        """Returns float32 audio shaped (channels, samples) and its sample rate."""
        with self._lock:
            self._load(quality)
            torch = self._torch
            from stable_audio_tools.inference.generation import generate_diffusion_cond

            seconds = float(min(seconds, MAX_SECONDS[quality]))
            conditioning = [{"prompt": prompt, "seconds_start": 0, "seconds_total": seconds}]
            if quality == "fast":
                params = dict(steps=8, cfg_scale=1.0, sampler_type="pingpong")
                negative = None  # the small model runs without guidance, so negatives do nothing
            else:
                params = dict(steps=settings.hq_steps, cfg_scale=7.0, sigma_min=0.3,
                              sigma_max=500, sampler_type="dpmpp-3m-sde")
                negative = ([{"prompt": negative_prompt, "seconds_start": 0, "seconds_total": seconds}]
                            if negative_prompt else None)

            with torch.inference_mode():
                output = generate_diffusion_cond(
                    self._model,
                    conditioning=conditioning,
                    negative_conditioning=negative,
                    sample_size=self._config["sample_size"],
                    seed=seed,
                    device=self.device,
                    **params,
                )
            # (batch, channels, samples) -> (channels, samples)
            audio = output[0].to(torch.float32).cpu().numpy()
            if self.device == "cuda":
                torch.cuda.empty_cache()
            return audio, int(self._config["sample_rate"])
