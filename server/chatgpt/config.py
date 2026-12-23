from __future__ import annotations

import os
from pathlib import Path

from dotenv import load_dotenv
from pydantic import BaseModel, Field

BASE_DIR = Path(__file__).resolve().parent
load_dotenv(BASE_DIR / ".env")


class Settings(BaseModel):
    host: str = Field(default="0.0.0.0")
    port: int = Field(default=8443, ge=1, le=65535)
    api_token: str = Field(default="")
    codex_bin: str = Field(default="codex")
    codex_sessions_dir: Path = Field(
        default_factory=lambda: Path("~/.codex/sessions").expanduser()
    )
    db_path: Path = Field(default_factory=lambda: BASE_DIR / "data" / "chatgpt_usage.db")
    timezone: str = Field(default="America/Sao_Paulo")
    cache_ttl_seconds: int = Field(default=30, ge=5, le=3600)
    request_timeout_seconds: float = Field(default=15.0, ge=2.0, le=120.0)
    active_session_window_seconds: int = Field(default=180, ge=10, le=3600)
    ssl_certfile: str | None = Field(default=None)
    ssl_keyfile: str | None = Field(default=None)

    @classmethod
    def from_env(cls) -> "Settings":
        raw_db = os.getenv("CHATGPT_DB_PATH", "data/chatgpt_usage.db").strip()
        db_path = Path(raw_db).expanduser()
        if not db_path.is_absolute():
            db_path = BASE_DIR / db_path

        raw_sessions = os.getenv("CODEX_SESSIONS_DIR", "~/.codex/sessions").strip()
        sessions_dir = Path(raw_sessions).expanduser()

        cert = os.getenv("CHATGPT_SSL_CERTFILE", "").strip() or None
        key = os.getenv("CHATGPT_SSL_KEYFILE", "").strip() or None

        return cls(
            host=os.getenv("CHATGPT_SERVER_HOST", "0.0.0.0").strip(),
            port=int(os.getenv("CHATGPT_SERVER_PORT", "8443")),
            api_token=os.getenv("CHATGPT_SERVER_TOKEN", "").strip(),
            codex_bin=os.getenv("CODEX_BIN", "codex").strip() or "codex",
            codex_sessions_dir=sessions_dir,
            db_path=db_path,
            timezone=os.getenv("CHATGPT_TIMEZONE", "America/Sao_Paulo").strip()
            or "America/Sao_Paulo",
            cache_ttl_seconds=int(os.getenv("CHATGPT_CACHE_TTL_SECONDS", "30")),
            request_timeout_seconds=float(
                os.getenv("CHATGPT_REQUEST_TIMEOUT_SECONDS", "15")
            ),
            active_session_window_seconds=int(
                os.getenv("CHATGPT_ACTIVE_SESSION_WINDOW_SECONDS", "180")
            ),
            ssl_certfile=cert,
            ssl_keyfile=key,
        )
