import logging

import uvicorn

from .config import settings
from .server import app


def main() -> None:
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    logging.getLogger(__name__).info("PromptSampler engine on http://%s:%d, saving to %s",
                                     settings.host, settings.port, settings.output_dir)
    uvicorn.run(app, host=settings.host, port=settings.port, log_level="warning")


if __name__ == "__main__":
    main()
