import sys
from pathlib import Path
from typing import Any

from fastapi.testclient import TestClient

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from config import Settings
from database.database import UsageDatabase
from main import create_app
from services.codex_service import CodexAppServerClient
from services.token_tracker import TokenTracker


class FakeCodexClient(CodexAppServerClient):
    def __init__(self, settings, db, token_tracker, payload: dict[str, Any]):
        super().__init__(settings=settings, db=db, token_tracker=token_tracker)
        self._fake_payload = payload

    async def start(self) -> None:
        return None

    async def stop(self) -> None:
        return None

    async def get_usage(self, force_refresh: bool = False) -> dict[str, Any]:
        return self._fake_payload


def test_api_auth_and_usage_response(tmp_path):
    settings = Settings(
        api_token="super-secret-token",
        db_path=tmp_path / "test.db",
        codex_sessions_dir=tmp_path / "no_sessions",
    )
    db = UsageDatabase(settings.db_path)
    tracker = TokenTracker(db=db, timezone=settings.timezone)
    sample = {
        "provider": "chatgpt",
        "plan": "Plus",
        "online": True,
        "status": "ok",
        "limit_scope": "codex",
        "limit_name": "Codex",
        "coding_active": True,
        "limits": {
            "five_hour": {
                "remaining_percent": 68,
                "reset_at": 1797984000,
                "window_minutes": 300,
            },
            "weekly": {
                "remaining_percent": 43,
                "reset_at": 1798416000,
                "window_minutes": 10080,
            },
        },
        "tokens": {
            "today": 184520,
            "week": 1250000,
            "today_input": 120000,
            "today_output": 64520,
            "today_cached": 80000,
            "today_reasoning": 14000,
            "week_input": 900000,
            "week_output": 350000,
            "week_cached": 500000,
            "week_reasoning": 95000,
            "last_event_at": 1797970000,
            "scope": "local",
        },
        "updated_at": 1797970000,
        "stale": False,
    }
    fake_client = FakeCodexClient(settings, db, tracker, sample)
    app = create_app(
        settings=settings, codex_client=fake_client, db=db, token_tracker=tracker
    )

    with TestClient(app) as client:
        # Missing auth -> 401
        assert client.get("/api/chatgpt/usage").status_code == 401
        # Wrong token -> 401
        assert (
            client.get(
                "/api/chatgpt/usage",
                headers={"Authorization": "Bearer wrong-token"},
            ).status_code
            == 401
        )
        # Valid token -> 200 with full contract
        resp = client.get(
            "/api/chatgpt/usage",
            headers={"Authorization": "Bearer super-secret-token"},
        )
        assert resp.status_code == 200
        body = resp.json()
        assert body["provider"] == "chatgpt"
        assert body["plan"] == "Plus"
        assert body["limits"]["five_hour"]["remaining_percent"] == 68
        assert body["limits"]["weekly"]["remaining_percent"] == 43
        assert body["tokens"]["today"] == 184520
        assert body["tokens"]["scope"] == "local"
        assert body["stale"] is False

        # History endpoint
        hist = client.get(
            "/api/chatgpt/history",
            headers={"Authorization": "Bearer super-secret-token"},
        )
        assert hist.status_code == 200
        assert "snapshots" in hist.json()
        assert "token_events" in hist.json()

        # Health endpoint
        health = client.get("/api/chatgpt/health")
        assert health.status_code == 200
        assert health.json()["ok"] is True

    db.close()


def test_api_returns_stale_fallback_when_codex_missing(tmp_path):
    settings = Settings(
        api_token="secret-token",
        codex_bin="codex-binary-that-does-not-exist",
        db_path=tmp_path / "stale.db",
        codex_sessions_dir=tmp_path / "no_sessions",
    )
    db = UsageDatabase(settings.db_path)
    db.record_usage_snapshot(
        timestamp=1797970000,
        plan="Plus",
        limit_scope="codex",
        limit_name="Codex",
        five_hour_remaining=75,
        five_hour_reset_at=1797984000,
        five_hour_window_mins=300,
        weekly_remaining=52,
        weekly_reset_at=1798416000,
        weekly_window_mins=10080,
    )
    tracker = TokenTracker(db=db, timezone=settings.timezone)
    real_client = CodexAppServerClient(settings=settings, db=db, token_tracker=tracker)
    app = create_app(
        settings=settings, codex_client=real_client, db=db, token_tracker=tracker
    )

    with TestClient(app) as client:
        resp = client.get(
            "/api/chatgpt/usage",
            headers={"Authorization": "Bearer secret-token"},
        )
        assert resp.status_code == 200
        body = resp.json()
        assert body["online"] is False
        assert body["stale"] is True
        assert body["status"] == "codex_missing"
        assert body["limits"]["five_hour"]["remaining_percent"] == 75
        assert body["limits"]["weekly"]["remaining_percent"] == 52

    db.close()
