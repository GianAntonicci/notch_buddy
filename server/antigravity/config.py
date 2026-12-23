from __future__ import annotations

import os
from pathlib import Path

from dotenv import load_dotenv
from pydantic import BaseModel, Field

BASE_DIR = Path(__file__).resolve().parent
load_dotenv(BASE_DIR / ".env")


class Settings(BaseModel):
    host: str = Field(default="0.0.0.0")
    port: int = Field(default=8001, ge=1, le=65535)
    api_token: str = Field(default="")
    antigravity_cli_bin: str = Field(default="agy")
    gemini_cli_bin: str = Field(default="gemini")
    telemetry_file: Path | None = Field(default=None)
    db_path: Path = Field(
        default_factory=lambda: BASE_DIR / "data" / "antigravity_usage.db"
    )
    timezone: str = Field(default="America/Sao_Paulo")
    cache_ttl_seconds: int = Field(default=30, ge=5, le=3600)
    request_timeout_seconds: float = Field(default=15.0, ge=2.0, le=120.0)
    active_session_window_seconds: int = Field(default=180, ge=10, le=3600)
    ssl_certfile: str | None = Field(default=None)
    ssl_keyfile: str | None = Field(default=None)

    @classmethod
    def from_env(cls) -> "Settings":
        raw_db = os.getenv("ANTIGRAVITY_DB_PATH", "data/antigravity_usage.db").strip()
        db_path = Path(raw_db).expanduser()
        if not db_path.is_absolute():
            db_path = BASE_DIR / db_path

        raw_telemetry = os.getenv("ANTIGRAVITY_TELEMETRY_FILE", "").strip()
        telemetry_file: Path | None = None
        if raw_telemetry:
            telemetry_file = Path(raw_telemetry).expanduser()
            if not telemetry_file.is_absolute():
                telemetry_file = BASE_DIR / telemetry_file

        cert = os.getenv("ANTIGRAVITY_SSL_CERTFILE", "").strip() or None
        key = os.getenv("ANTIGRAVITY_SSL_KEYFILE", "").strip() or None

        return cls(
            host=os.getenv("ANTIGRAVITY_SERVER_HOST", "0.0.0.0").strip(),
            port=int(os.getenv("ANTIGRAVITY_SERVER_PORT", "8001")),
            api_token=os.getenv("ANTIGRAVITY_SERVER_TOKEN", "").strip(),
            antigravity_cli_bin=os.getenv("ANTIGRAVITY_CLI_BIN", "agy").strip() or "agy",
            gemini_cli_bin=os.getenv("GEMINI_CLI_BIN", "gemini").strip() or "gemini",
            telemetry_file=telemetry_file,
            db_path=db_path,
            timezone=os.getenv("ANTIGRAVITY_TIMEZONE", "America/Sao_Paulo").strip()
            or "America/Sao_Paulo",
            cache_ttl_seconds=int(os.getenv("ANTIGRAVITY_CACHE_TTL_SECONDS", "30")),
            request_timeout_seconds=float(
                os.getenv("ANTIGRAVITY_REQUEST_TIMEOUT_SECONDS", "15")
            ),
            active_session_window_seconds=int(
                os.getenv("ANTIGRAVITY_ACTIVE_SESSION_WINDOW_SECONDS", "180")
            ),
            ssl_certfile=cert,
            ssl_keyfile=key,
        )
