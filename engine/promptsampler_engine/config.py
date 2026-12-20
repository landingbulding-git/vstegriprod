"""Engine settings. Values come from environment variables or engine/.env."""
import os
from dataclasses import dataclass, field
from pathlib import Path

ENGINE_DIR = Path(__file__).resolve().parent.parent


def _load_dotenv(path: Path) -> None:
    if not path.exists():
        return
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        os.environ.setdefault(key.strip(), value.strip().strip('"').strip("'"))


_load_dotenv(ENGINE_DIR / ".env")


def _env(name: str, default: str) -> str:
    return os.environ.get(name, default)


@dataclass(frozen=True)
class Settings:
    host: str = _env("PS_HOST", "127.0.0.1")
    port: int = int(_env("PS_PORT", "7861"))
    # Claude model that turns the user's words into a generation recipe.
    claude_model: str = _env("PS_CLAUDE_MODEL", "claude-opus-5-5")
    # Audio models: "fast" is the default, "hq" is the optional high-quality mode.
    model_fast: str = _env("PS_MODEL_FAST", "stabilityai/stable-audio-open-small")
    model_hq: str = _env("PS_MODEL_HQ", "stabilityai/stable-audio-open-1.0")
    hq_steps: int = int(_env("PS_HQ_STEPS", "100"))
    device: str = _env("PS_DEVICE", "auto")  # auto | cuda | cpu
    half: str = _env("PS_HALF", "auto")  # auto | 1 | 0
    output_dir: Path = field(
        default_factory=lambda: Path(
            _env("PS_OUTPUT_DIR", str(Path.home() / "Documents" / "PromptSampler"))
        )
    )


settings = Settings()
