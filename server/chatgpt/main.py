from __future__ import annotations

import logging
import secrets
from contextlib import asynccontextmanager
from typing import Any

import uvicorn
from fastapi import Depends, FastAPI, Header, HTTPException, Query, status
from pydantic import BaseModel

from config import Settings
from database.database import UsageDatabase
from services.codex_service import CodexAppServerClient
from services.token_tracker import TokenTracker

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
)
logger = logging.getLogger("chatgpt_server")


class LimitWindowModel(BaseModel):
    remaining_percent: int | None = None
    reset_at: int | None = None
    window_minutes: int | None = None


class LimitsModel(BaseModel):
    five_hour: LimitWindowModel | None = None
    weekly: LimitWindowModel | None = None


class TokensModel(BaseModel):
    today: int = 0
    week: int = 0
    today_input: int = 0
    today_output: int = 0
    today_cached: int = 0
    today_reasoning: int = 0
    week_input: int = 0
    week_output: int = 0
    week_cached: int = 0
    week_reasoning: int = 0
    last_event_at: int | None = None
    scope: str = "local"


class UsageResponse(BaseModel):
    provider: str = "chatgpt"
    plan: str | None = None
    online: bool = False
    status: str = "ok"
    limit_scope: str | None = None
    limit_name: str | None = None
    coding_active: bool = False
    limits: LimitsModel
    tokens: TokensModel
    updated_at: int | None = None
    stale: bool = False


def create_app(
    settings: Settings | None = None,
    codex_client: CodexAppServerClient | None = None,
    db: UsageDatabase | None = None,
    token_tracker: TokenTracker | None = None,
) -> FastAPI:
    cfg = settings or Settings.from_env()
    database = db or UsageDatabase(cfg.db_path)
    tracker = token_tracker or TokenTracker(
        db=database,
        timezone=cfg.timezone,
        sessions_dir=cfg.codex_sessions_dir,
        active_window_seconds=cfg.active_session_window_seconds,
    )
    client = codex_client or CodexAppServerClient(
        settings=cfg, db=database, token_tracker=tracker
    )

    @asynccontextmanager
    async def lifespan(_app: FastAPI):
        if not cfg.api_token:
            logger.warning(
                "CHATGPT_SERVER_TOKEN nao configurado: endpoints protegidos retornarao 503."
            )
        await client.start()
        try:
            yield
        finally:
            await client.stop()
            if db is None:
                database.close()

    app = FastAPI(
        title="Notch Buddy — ChatGPT/Codex Usage Server",
        version="1.0.0",
        lifespan=lifespan,
    )

    def verify_token(
        authorization: str | None = Header(default=None),
    ) -> None:
        if not cfg.api_token:
            raise HTTPException(
                status_code=status.HTTP_503_SERVICE_UNAVAILABLE,
                detail="Servidor sem CHATGPT_SERVER_TOKEN configurado.",
            )
        if not authorization or not authorization.startswith("Bearer "):
            raise HTTPException(
                status_code=status.HTTP_401_UNAUTHORIZED,
                detail="Token de autenticacao ausente.",
            )
        supplied = authorization[len("Bearer ") :].strip()
        if not secrets.compare_digest(supplied, cfg.api_token):
            raise HTTPException(
                status_code=status.HTTP_401_UNAUTHORIZED,
                detail="Token de autenticacao invalido.",
            )

    @app.get(
        "/api/chatgpt/usage",
        response_model=UsageResponse,
        dependencies=[Depends(verify_token)],
    )
    async def get_usage(refresh: bool = Query(default=False)) -> dict[str, Any]:
        return await client.get_usage(force_refresh=refresh)

    @app.get(
        "/api/chatgpt/history",
        dependencies=[Depends(verify_token)],
    )
    async def get_history(
        limit: int = Query(default=50, ge=1, le=500),
    ) -> dict[str, Any]:
        return database.get_history(limit=limit)

    @app.get("/api/chatgpt/health")
    async def get_health() -> dict[str, Any]:
        codex_health = client.health_info()
        db_ok = database.health_check()
        return {
            "ok": db_ok and bool(cfg.api_token),
            "database": "ok" if db_ok else "error",
            "auth_configured": bool(cfg.api_token),
            "codex": codex_health,
        }

    return app


app = create_app()


def main() -> None:
    cfg = Settings.from_env()
    run_kwargs: dict[str, Any] = {
        "host": cfg.host,
        "port": cfg.port,
        "log_level": "info",
    }
    if cfg.ssl_certfile and cfg.ssl_keyfile:
        run_kwargs["ssl_certfile"] = cfg.ssl_certfile
        run_kwargs["ssl_keyfile"] = cfg.ssl_keyfile
    uvicorn.run("main:app", **run_kwargs)


if __name__ == "__main__":
    main()
