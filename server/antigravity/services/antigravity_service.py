from __future__ import annotations

import asyncio
import json
import logging
import re
import time
from abc import ABC, abstractmethod
from datetime import datetime
from typing import Any

from config import Settings
from database.database import AntigravityDatabase
from services.token_tracker import TokenTracker

logger = logging.getLogger(__name__)

WINDOW_NAME_TO_MINUTES: dict[str, int] = {
    "5h": 300,
    "5_hour": 300,
    "five_hour": 300,
    "daily": 1440,
    "24h": 1440,
    "1d": 1440,
    "weekly": 10080,
    "7d": 10080,
}


def slugify_group_id(name: str) -> str:
    slug = re.sub(r"[^a-z0-9]+", "-", name.strip().lower()).strip("-")
    return slug or "default"


def parse_iso_epoch(value: Any) -> int | None:
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return int(value)
    if isinstance(value, str) and value.strip():
        try:
            dt = datetime.fromisoformat(value.strip().replace("Z", "+00:00"))
            return int(dt.timestamp())
        except ValueError:
            return None
    return None


def parse_window_minutes(bucket: dict[str, Any]) -> int | None:
    for key in ("window_minutes", "windowDurationMins", "duration_minutes"):
        val = bucket.get(key)
        if isinstance(val, (int, float)) and not isinstance(val, bool) and val > 0:
            return int(val)

    win = bucket.get("window")
    if isinstance(win, str) and win.strip():
        key = win.strip().lower()
        if key in WINDOW_NAME_TO_MINUTES:
            return WINDOW_NAME_TO_MINUTES[key]
        m = re.match(r"^(\d+)\s*([hdm])$", key)
        if m:
            qty = int(m.group(1))
            unit = m.group(2)
            if unit == "m":
                return qty
            if unit == "h":
                return qty * 60
            if unit == "d":
                return qty * 1440

    label = str(bucket.get("name") or bucket.get("id") or "").lower()
    if "5h" in label or "five hour" in label or "5-hour" in label:
        return 300
    if "daily" in label or "24h" in label:
        return 1440
    if "weekly" in label or "7d" in label:
        return 10080
    return None


def parse_remaining_percent(bucket: dict[str, Any]) -> int | None:
    frac = bucket.get("remaining_fraction")
    if isinstance(frac, (int, float)) and not isinstance(frac, bool):
        return max(0, min(100, int(round(float(frac) * 100.0))))

    rem = bucket.get("remaining_percent")
    if isinstance(rem, (int, float)) and not isinstance(rem, bool):
        return max(0, min(100, int(round(float(rem)))))

    used = bucket.get("used_percent", bucket.get("usedPercent"))
    if isinstance(used, (int, float)) and not isinstance(used, bool):
        return max(0, min(100, int(round(100.0 - float(used)))))

    return None


def parse_models_from_group(group: dict[str, Any]) -> list[str]:
    models_field = group.get("models")
    if isinstance(models_field, list):
        return [str(m).strip() for m in models_field if str(m).strip()]

    desc = group.get("description")
    if isinstance(desc, str) and desc.strip():
        match = re.search(r"models\s+within\s+this\s+group\s*:\s*(.+)$", desc, re.I)
        if match:
            raw_list = match.group(1).strip().rstrip(".")
            return [item.strip() for item in raw_list.split(",") if item.strip()]
    return []


def parse_agy_usage_payload(payload: dict[str, Any]) -> dict[str, Any]:
    """Parse official `agy usage --json` output dynamically without hardcoding models."""
    command = payload.get("command") if isinstance(payload.get("command"), dict) else {}
    data = command.get("data") if isinstance(command.get("data"), dict) else {}

    plan_raw = data.get("plan") or payload.get("plan")
    plan = str(plan_raw).strip() if isinstance(plan_raw, str) and plan_raw.strip() else None

    credits_raw = data.get("credits") or payload.get("credits")
    credits = credits_raw if isinstance(credits_raw, dict) else None

    raw_groups = data.get("groups")
    groups: list[dict[str, Any]] = []

    if isinstance(raw_groups, list):
        for raw_group in raw_groups:
            if not isinstance(raw_group, dict):
                continue
            name = str(raw_group.get("name") or "").strip()
            if not name:
                continue
            group_id = str(raw_group.get("id") or slugify_group_id(name))
            models = parse_models_from_group(raw_group)

            limits: list[dict[str, Any]] = []
            seen_bucket_keys: set[tuple[int | None, str | None]] = set()
            raw_buckets = raw_group.get("buckets")
            if isinstance(raw_buckets, list):
                for bucket in raw_buckets:
                    if not isinstance(bucket, dict):
                        continue
                    rem_pct = parse_remaining_percent(bucket)
                    win_mins = parse_window_minutes(bucket)
                    reset_at = parse_iso_epoch(
                        bucket.get("reset_time", bucket.get("reset_at"))
                    )
                    bucket_id = (
                        str(bucket["id"]) if bucket.get("id") is not None else None
                    )
                    dedup_key = (win_mins, bucket_id)
                    if dedup_key in seen_bucket_keys:
                        continue
                    seen_bucket_keys.add(dedup_key)

                    limits.append(
                        {
                            "id": bucket_id,
                            "name": bucket.get("name"),
                            "window_minutes": win_mins,
                            "remaining_percent": rem_pct,
                            "reset_at": reset_at,
                        }
                    )

            # Sort windows from shortest (5h) to longest (daily, weekly)
            limits.sort(
                key=lambda item: (
                    item["window_minutes"] is None,
                    item["window_minutes"] or 0,
                )
            )

            groups.append(
                {
                    "id": group_id,
                    "name": name,
                    "models": models,
                    "limits": limits,
                    "scope": "antigravity",
                }
            )

    return {
        "plan": plan,
        "credits": credits,
        "groups": groups,
    }


class UsageSourceAdapter(ABC):
    """Pluggable adapter interface so quota sources can be swapped without touching firmware."""

    @abstractmethod
    async def fetch_quota(self) -> dict[str, Any]:
        raise NotImplementedError


class AgyCliAdapter(UsageSourceAdapter):
    """Official Antigravity CLI adapter using `agy usage --json`."""

    def __init__(self, cli_bin: str = "agy", timeout_seconds: float = 15.0) -> None:
        self.cli_bin = cli_bin
        self.timeout_seconds = timeout_seconds

    async def fetch_quota(self) -> dict[str, Any]:
        proc = await asyncio.create_subprocess_exec(
            self.cli_bin,
            "usage",
            "--json",
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
        )
        try:
            stdout, stderr = await asyncio.wait_for(
                proc.communicate(), timeout=self.timeout_seconds
            )
        except asyncio.TimeoutError:
            proc.kill()
            await proc.wait()
            raise TimeoutError("Timeout ao executar 'agy usage --json'")

        out_text = stdout.decode("utf-8", errors="ignore").strip()
        err_text = stderr.decode("utf-8", errors="ignore").strip()

        if proc.returncode != 0:
            combined = f"{out_text} {err_text}".lower()
            if any(
                kw in combined
                for kw in ("login", "sign in", "unauthenticated", "auth", "api key")
            ):
                raise PermissionError("Conta Google nao autenticada no Antigravity CLI")
            raise RuntimeError(f"agy usage retornou codigo {proc.returncode}")

        # Handle possible leading log lines before JSON object
        json_start = out_text.find("{")
        if json_start < 0:
            raise ValueError("Saida de 'agy usage --json' nao contem JSON valido")
        parsed = json.loads(out_text[json_start:])
        if not isinstance(parsed, dict):
            raise ValueError("JSON inesperado retornado por 'agy usage --json'")

        status_val = str(parsed.get("status") or "").upper()
        if status_val and status_val != "SUCCESS":
            resp_msg = str(parsed.get("response") or "").lower()
            if any(
                kw in resp_msg
                for kw in ("login", "sign in", "unauthenticated", "auth", "api key")
            ):
                raise PermissionError("Autenticacao Antigravity indisponivel ou expirada")
            raise RuntimeError(f"agy usage retornou status {status_val}")

        return parse_agy_usage_payload(parsed)


class AntigravityService:
    """Coordinates Antigravity quota polling, caching, SQLite snapshots, and token tracking."""

    def __init__(
        self,
        settings: Settings,
        db: AntigravityDatabase,
        token_tracker: TokenTracker,
        adapter: UsageSourceAdapter | None = None,
    ) -> None:
        self.settings = settings
        self.db = db
        self.token_tracker = token_tracker
        self.adapter = adapter or AgyCliAdapter(
            cli_bin=settings.antigravity_cli_bin,
            timeout_seconds=settings.request_timeout_seconds,
        )

        self._lock = asyncio.Lock()
        self._cached_payload: dict[str, Any] | None = None
        self._cache_ts: float = 0.0
        self._last_status: str = "starting"
        self._last_error: str | None = None

    async def get_usage(self, force_refresh: bool = False) -> dict[str, Any]:
        self.token_tracker.scan_telemetry_file()
        now = time.time()

        if (
            not force_refresh
            and self._cached_payload is not None
            and (now - self._cache_ts) < self.settings.cache_ttl_seconds
        ):
            payload = dict(self._cached_payload)
            payload["tokens"] = self.token_tracker.get_summary()
            payload["coding_active"] = self.token_tracker.is_coding_active()
            payload["task_processing"] = self.token_tracker.is_task_processing()
            return payload

        async with self._lock:
            now = time.time()
            if (
                not force_refresh
                and self._cached_payload is not None
                and (now - self._cache_ts) < self.settings.cache_ttl_seconds
            ):
                payload = dict(self._cached_payload)
                payload["tokens"] = self.token_tracker.get_summary()
                payload["coding_active"] = self.token_tracker.is_coding_active()
                payload["task_processing"] = self.token_tracker.is_task_processing()
                return payload

            return await self._refresh_usage()

    async def _refresh_usage(self) -> dict[str, Any]:
        now_int = int(time.time())
        tokens = self.token_tracker.get_summary(now_ts=now_int)
        coding_active = self.token_tracker.is_coding_active(now_ts=now_int)
        task_processing = self.token_tracker.is_task_processing(now_ts=now_int)

        try:
            fetched = await self.adapter.fetch_quota()
            groups = fetched.get("groups", [])
            plan = fetched.get("plan")
            credits = fetched.get("credits")

            self.db.record_quota_snapshot(
                timestamp=now_int,
                plan=plan,
                credits=credits,
                groups=groups,
            )

            payload: dict[str, Any] = {
                "provider": "antigravity",
                "plan": plan,
                "credits": credits,
                "online": True,
                "status": "ok",
                "coding_active": coding_active,
                "task_processing": task_processing,
                "groups": groups,
                "tokens": tokens,
                "updated_at": now_int,
                "stale": False,
            }
            self._cached_payload = payload
            self._cache_ts = time.time()
            self._last_status = "ok"
            self._last_error = None
            return payload

        except FileNotFoundError as exc:
            self._last_status = "cli_missing"
            self._last_error = str(exc)
            return self._build_fallback(
                status="cli_missing",
                tokens=tokens,
                coding_active=coding_active,
                task_processing=task_processing,
            )
        except PermissionError as exc:
            self._last_status = "auth_required"
            self._last_error = str(exc)
            return self._build_fallback(
                status="auth_required",
                tokens=tokens,
                coding_active=coding_active,
                task_processing=task_processing,
            )
        except Exception as exc:  # noqa: BLE001
            self._last_status = "cli_error"
            self._last_error = str(exc)
            logger.warning("Falha ao consultar Antigravity CLI: %s", exc)
            return self._build_fallback(
                status="cli_error",
                tokens=tokens,
                coding_active=coding_active,
                task_processing=task_processing,
            )

    def _build_fallback(
        self,
        *,
        status: str,
        tokens: dict[str, Any],
        coding_active: bool,
        task_processing: bool,
    ) -> dict[str, Any]:
        if self._cached_payload is not None:
            fb = dict(self._cached_payload)
            fb["online"] = False
            fb["status"] = status
            fb["stale"] = True
            fb["tokens"] = tokens
            fb["coding_active"] = coding_active
            fb["task_processing"] = task_processing
            return fb

        snap = self.db.get_latest_quota_snapshot()
        if snap is not None:
            return {
                "provider": "antigravity",
                "plan": snap["plan"],
                "credits": snap["credits"],
                "online": False,
                "status": status,
                "coding_active": coding_active,
                "task_processing": task_processing,
                "groups": snap["groups"],
                "tokens": tokens,
                "updated_at": snap["timestamp"],
                "stale": True,
            }

        return {
            "provider": "antigravity",
            "plan": None,
            "credits": None,
            "online": False,
            "status": status,
            "coding_active": coding_active,
            "task_processing": task_processing,
            "groups": [],
            "tokens": tokens,
            "updated_at": None,
            "stale": True,
        }

    def health_info(self) -> dict[str, Any]:
        return {
            "status": self._last_status,
            "last_error": self._last_error,
            "cache_age_seconds": int(time.time() - self._cache_ts)
            if self._cache_ts > 0
            else None,
        }
