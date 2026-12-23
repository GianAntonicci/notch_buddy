from __future__ import annotations

import logging
import secrets
from contextlib import asynccontextmanager
from typing import Any

import uvicorn
from fastapi import Depends, FastAPI, Header, HTTPException, Query, status
from pydantic import BaseModel

from config import Settings
from database.database import AntigravityDatabase
from services.antigravity_service import AntigravityService, UsageSourceAdapter
from services.gemini_service import GeminiCliService
from services.token_tracker import TokenTracker

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
)
logger = logging.getLogger("antigravity_server")


class LimitModel(BaseModel):
    id: str | None = None
    name: str | None = None
    window_minutes: int | None = None
    remaining_percent: int | None = None
    reset_at: int | None = None


class QuotaGroupModel(BaseModel):
    id: str
    name: str
    models: list[str] = []
    limits: list[LimitModel] = []
    scope: str = "antigravity"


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
    by_model_week: list[dict[str, Any]] = []
    last_event_at: int | None = None
    scope: str = "local"


class UsageResponse(BaseModel):
    provider: str = "antigravity"
    plan: str | None = None
    credits: dict[str, Any] | None = None
    online: bool = False
    status: str = "ok"
    coding_active: bool = False
    task_processing: bool = False
    groups: list[QuotaGroupModel] = []
    tokens: TokensModel
    updated_at: int | None = None
    stale: bool = False


def create_app(
    settings: Settings | None = None,
    service: AntigravityService | None = None,
    adapter: UsageSourceAdapter | None = None,
    db: AntigravityDatabase | None = None,
    token_tracker: TokenTracker | None = None,
) -> FastAPI:
    cfg = settings or Settings.from_env()
    database = db or AntigravityDatabase(cfg.db_path)
    tracker = token_tracker or TokenTracker(
        db=database,
        timezone=cfg.timezone,
        telemetry_file=cfg.telemetry_file,
        active_window_seconds=cfg.active_session_window_seconds,
    )
    ag_service = service or AntigravityService(
        settings=cfg, db=database, token_tracker=tracker, adapter=adapter
    )
    gemini_service = GeminiCliService(gemini_bin=cfg.gemini_cli_bin)

    @asynccontextmanager
    async def lifespan(_app: FastAPI):
        if not cfg.api_token:
            logger.warning(
                "ANTIGRAVITY_SERVER_TOKEN nao configurado: endpoints protegidos retornarao 503."
            )
        try:
            yield
        finally:
            if db is None:
                database.close()

    app = FastAPI(
        title="Notch Buddy — Google Antigravity / Gemini Usage Server",
        version="1.0.0",
        lifespan=lifespan,
    )

    def verify_token(
        authorization: str | None = Header(default=None),
    ) -> None:
        if not cfg.api_token:
            raise HTTPException(
                status_code=status.HTTP_503_SERVICE_UNAVAILABLE,
                detail="Servidor sem ANTIGRAVITY_SERVER_TOKEN configurado.",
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
        "/api/antigravity/usage",
        response_model=UsageResponse,
        dependencies=[Depends(verify_token)],
    )
    async def get_usage(refresh: bool = Query(default=False)) -> dict[str, Any]:
        return await ag_service.get_usage(force_refresh=refresh)

    @app.get(
        "/api/antigravity/models",
        dependencies=[Depends(verify_token)],
    )
    async def get_models(refresh: bool = Query(default=False)) -> dict[str, Any]:
        usage = await ag_service.get_usage(force_refresh=refresh)
        return {
            "provider": "antigravity",
            "online": usage["online"],
            "stale": usage["stale"],
            "groups": [
                {
                    "id": g["id"],
                    "name": g["name"],
                    "models": g["models"],
                    "scope": g.get("scope", "antigravity"),
                }
                for g in usage.get("groups", [])
            ],
            "updated_at": usage["updated_at"],
        }

    @app.get(
        "/api/antigravity/history",
        dependencies=[Depends(verify_token)],
    )
    async def get_history(
        limit: int = Query(default=50, ge=1, le=500),
    ) -> dict[str, Any]:
        return database.get_history(limit=limit)

    @app.get("/api/antigravity/health")
    async def get_health() -> dict[str, Any]:
        db_ok = database.health_check()
        return {
            "ok": db_ok and bool(cfg.api_token),
            "database": "ok" if db_ok else "error",
            "auth_configured": bool(cfg.api_token),
            "antigravity": ag_service.health_info(),
            "gemini_cli": gemini_service.status(),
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
