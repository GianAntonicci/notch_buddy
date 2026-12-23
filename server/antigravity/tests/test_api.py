import sys
from pathlib import Path
from typing import Any

from fastapi.testclient import TestClient

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from config import Settings
from database.database import AntigravityDatabase
from main import create_app
from services.antigravity_service import UsageSourceAdapter


class FakeAdapter(UsageSourceAdapter):
    def __init__(self, result: dict[str, Any] | Exception):
        self._result = result

    async def fetch_quota(self) -> dict[str, Any]:
        if isinstance(self._result, Exception):
            raise self._result
        return self._result


def test_api_auth_usage_models_history_and_health(tmp_path):
    settings = Settings(
        api_token="ag-secret-token",
        db_path=tmp_path / "ag.db",
    )
    adapter = FakeAdapter(
        {
            "plan": "Google AI Pro",
            "credits": None,
            "groups": [
                {
                    "id": "gemini-models",
                    "name": "Gemini Models",
                    "models": ["Gemini Pro", "Gemini Flash"],
                    "limits": [
                        {
                            "id": "gemini-5h",
                            "name": "Five Hour Limit Remaining",
                            "window_minutes": 300,
                            "remaining_percent": 82,
                            "reset_at": 1797984000,
                        },
                        {
                            "id": "gemini-weekly",
                            "name": "Weekly Limit Remaining",
                            "window_minutes": 10080,
                            "remaining_percent": 54,
                            "reset_at": 1798416000,
                        },
                    ],
                    "scope": "antigravity",
                }
            ],
        }
    )
    app = create_app(settings=settings, adapter=adapter)

    with TestClient(app) as client:
        assert client.get("/api/antigravity/usage").status_code == 401
        assert (
            client.get(
                "/api/antigravity/usage",
                headers={"Authorization": "Bearer wrong"},
            ).status_code
            == 401
        )

        headers = {"Authorization": "Bearer ag-secret-token"}
        usage = client.get("/api/antigravity/usage", headers=headers)
        assert usage.status_code == 200
        body = usage.json()
        assert body["provider"] == "antigravity"
        assert body["plan"] == "Google AI Pro"
        assert body["online"] is True
        assert body["stale"] is False
        assert len(body["groups"]) == 1
        assert body["groups"][0]["limits"][0]["remaining_percent"] == 82

        models = client.get("/api/antigravity/models", headers=headers)
        assert models.status_code == 200
        assert models.json()["groups"][0]["models"] == ["Gemini Pro", "Gemini Flash"]

        history = client.get("/api/antigravity/history", headers=headers)
        assert history.status_code == 200
        assert len(history.json()["snapshots"]) == 1

        health = client.get("/api/antigravity/health")
        assert health.status_code == 200
        assert health.json()["ok"] is True


def test_api_stale_fallback_when_cli_missing_or_auth_expired(tmp_path):
    db_path = tmp_path / "stale.db"
    db = AntigravityDatabase(db_path)
    db.record_quota_snapshot(
        timestamp=1797970000,
        plan="Google AI Pro",
        credits=None,
        groups=[
            {
                "id": "gemini-models",
                "name": "Gemini Models",
                "models": ["Gemini Pro"],
                "limits": [
                    {
                        "id": "gemini-5h",
                        "window_minutes": 300,
                        "remaining_percent": 70,
                        "reset_at": 1797984000,
                    }
                ],
                "scope": "antigravity",
            }
        ],
    )
    db.close()

    settings = Settings(api_token="ag-secret", db_path=db_path)
    app = create_app(
        settings=settings,
        adapter=FakeAdapter(PermissionError("Auth expirada")),
    )
    with TestClient(app) as client:
        resp = client.get(
            "/api/antigravity/usage",
            headers={"Authorization": "Bearer ag-secret"},
        )
        assert resp.status_code == 200
        body = resp.json()
        assert body["online"] is False
        assert body["stale"] is True
        assert body["status"] == "auth_required"
        assert body["groups"][0]["limits"][0]["remaining_percent"] == 70
