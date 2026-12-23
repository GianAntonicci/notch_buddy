from __future__ import annotations

import shutil
from typing import Any


class GeminiCliService:
    """Optional adapter for standalone Gemini CLI availability checks.

    Keeps Gemini CLI strictly separated from Google Antigravity quotas and
    never invokes paid Gemini API keys or text generation prompts.
    """

    def __init__(self, gemini_bin: str = "gemini") -> None:
        self.gemini_bin = gemini_bin

    def status(self) -> dict[str, Any]:
        path = shutil.which(self.gemini_bin)
        return {
            "scope": "gemini_cli",
            "installed": path is not None,
            "quota_supported": False,
        }
