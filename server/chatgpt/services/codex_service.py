from __future__ import annotations

import asyncio
import json
import logging
import time
from typing import Any

from config import Settings
from database.database import UsageDatabase
from services.token_tracker import TokenTracker

logger = logging.getLogger(__name__)

PLAN_DISPLAY_NAMES: dict[str, str] = {
    "free": "Free",
    "go": "Go",
    "plus": "Plus",
    "pro": "Pro",
    "prolite": "Pro Lite",
    "promax": "Pro Max",
    "team": "Team",
    "business": "Business",
    "enterprise": "Enterprise",
    "edu": "Edu",
    "edu_plus": "Edu Plus",
    "edu_pro": "Edu Pro",
}


def format_plan_name(raw_plan: str | None) -> str | None:
    if not raw_plan or raw_plan.lower() == "unknown":
        return None
    key = raw_plan.strip().lower()
    if key in PLAN_DISPLAY_NAMES:
        return PLAN_DISPLAY_NAMES[key]
    return raw_plan.replace("_", " ").strip().title()


def compute_remaining_percent(used_percent: Any) -> int | None:
    if used_percent is None or isinstance(used_percent, bool):
        return None
    try:
        used = float(used_percent)
    except (TypeError, ValueError):
        return None
    remaining = int(round(100.0 - used))
    return max(0, min(100, remaining))


def parse_rate_limit_window(window: Any) -> dict[str, int | None] | None:
    if not isinstance(window, dict):
        return None
    remaining = compute_remaining_percent(window.get("usedPercent"))
    if remaining is None:
        return None

    resets_raw = window.get("resetsAt")
    reset_at = int(resets_raw) if isinstance(resets_raw, (int, float)) else None

    dur_raw = window.get("windowDurationMins")
    window_mins = int(dur_raw) if isinstance(dur_raw, (int, float)) else None

    return {
        "remaining_percent": remaining,
        "reset_at": reset_at,
        "window_minutes": window_mins,
    }


def _select_primary_bucket(
    rate_limits_response: dict[str, Any]
) -> tuple[dict[str, Any] | None, str | None, str | None]:
    """Select the primary subscription rate-limit bucket and identify its scope."""
    by_id = rate_limits_response.get("rateLimitsByLimitId")
    if isinstance(by_id, dict) and by_id:
        # Prefer the main shared codex/subscription bucket when present.
        for preferred in ("codex", "chatgpt", "default"):
            if preferred in by_id and isinstance(by_id[preferred], dict):
                bucket = by_id[preferred]
                scope = bucket.get("limitId") or preferred
                name = bucket.get("limitName") or scope
                return bucket, str(scope), str(name)
        first_key, first_bucket = next(iter(by_id.items()))
        if isinstance(first_bucket, dict):
            scope = first_bucket.get("limitId") or first_key
            name = first_bucket.get("limitName") or scope
            return first_bucket, str(scope), str(name)

    legacy = rate_limits_response.get("rateLimits")
    if isinstance(legacy, dict):
        scope = legacy.get("limitId") or "codex"
        name = legacy.get("limitName") or scope
        return legacy, str(scope), str(name)

    return None, None, None


def extract_limits_and_plan(
    account_response: dict[str, Any] | None,
    rate_limits_response: dict[str, Any] | None,
) -> dict[str, Any]:
    """Parse official Codex account/read and account/rateLimits/read payloads.

    Identifies 5-hour and weekly windows strictly by `windowDurationMins` rather
    than assuming `primary` or `secondary` positions.
    """
    plan_raw: str | None = None
    auth_mode: str | None = None
    requires_auth = False

    if isinstance(account_response, dict):
        requires_auth = bool(account_response.get("requiresOpenaiAuth", False))
        account = account_response.get("account")
        if isinstance(account, dict):
            auth_mode = account.get("type")
            if isinstance(account.get("planType"), str):
                plan_raw = account["planType"]

    five_hour: dict[str, int | None] | None = None
    weekly: dict[str, int | None] | None = None
    limit_scope: str | None = None
    limit_name: str | None = None

    if isinstance(rate_limits_response, dict):
        bucket, limit_scope, limit_name = _select_primary_bucket(rate_limits_response)
        if isinstance(bucket, dict):
            if plan_raw is None and isinstance(bucket.get("planType"), str):
                plan_raw = bucket["planType"]

            windows = [
                parse_rate_limit_window(bucket.get("primary")),
                parse_rate_limit_window(bucket.get("secondary")),
            ]
            for win in windows:
                if win is None:
                    continue
                mins = win.get("window_minutes")
                if mins is None:
                    continue
                if 240 <= mins <= 360 and five_hour is None:
                    five_hour = win
                elif 8640 <= mins <= 11520 and weekly is None:
                    weekly = win

    return {
        "plan": format_plan_name(plan_raw),
        "auth_mode": auth_mode,
        "requires_auth": requires_auth,
        "limit_scope": limit_scope,
        "limit_name": limit_name,
        "five_hour": five_hour,
        "weekly": weekly,
    }


class CodexAppServerClient:
    """Manages a persistent `codex app-server --stdio` JSON-RPC subprocess."""

    def __init__(
        self,
        settings: Settings,
        db: UsageDatabase,
        token_tracker: TokenTracker,
    ) -> None:
        self.settings = settings
        self.db = db
        self.token_tracker = token_tracker

        self._proc: asyncio.subprocess.Process | None = None
        self._reader_task: asyncio.Task[None] | None = None
        self._stderr_task: asyncio.Task[None] | None = None
        self._pending: dict[int, asyncio.Future[dict[str, Any]]] = {}
        self._next_id = 1
        self._io_lock = asyncio.Lock()
        self._refresh_lock = asyncio.Lock()
        self._initialized = False

        self._cached_payload: dict[str, Any] | None = None
        self._cache_ts: float = 0.0
        self._last_status: str = "starting"
        self._last_error: str | None = None
        self._live_rate_limits: dict[str, Any] | None = None

    async def start(self) -> None:
        """Start the subprocess lazily; failure here does not crash FastAPI startup."""
        try:
            await self._ensure_process()
        except Exception as exc:  # noqa: BLE001
            self._last_error = str(exc)
            logger.warning("Codex app-server nao iniciou no boot: %s", exc)

    async def stop(self) -> None:
        self._initialized = False
        for fut in self._pending.values():
            if not fut.done():
                fut.set_exception(RuntimeError("Codex app-server encerrado"))
        self._pending.clear()

        if self._reader_task is not None:
            self._reader_task.cancel()
            self._reader_task = None
        if self._stderr_task is not None:
            self._stderr_task.cancel()
            self._stderr_task = None
        if self._proc is not None:
            try:
                self._proc.terminate()
                await asyncio.wait_for(self._proc.wait(), timeout=3.0)
            except Exception:  # noqa: BLE001
                try:
                    self._proc.kill()
                except ProcessLookupError:
                    pass
            self._proc = None

    async def _ensure_process(self) -> None:
        if (
            self._proc is not None
            and self._proc.returncode is None
            and self._initialized
        ):
            return

        await self.stop()

        try:
            self._proc = await asyncio.create_subprocess_exec(
                self.settings.codex_bin,
                "app-server",
                "--stdio",
                stdin=asyncio.subprocess.PIPE,
                stdout=asyncio.subprocess.PIPE,
                stderr=asyncio.subprocess.PIPE,
            )
        except FileNotFoundError as exc:
            self._last_status = "codex_missing"
            raise FileNotFoundError(
                f"Binario '{self.settings.codex_bin}' nao encontrado no PATH."
            ) from exc

        self._reader_task = asyncio.create_task(self._read_stdout_loop())
        self._stderr_task = asyncio.create_task(self._read_stderr_loop())

        # Official JSON-RPC handshake: initialize -> response -> initialized notification
        await self._send_request(
            "initialize",
            {
                "clientInfo": {
                    "name": "notch-buddy-server",
                    "title": "Notch Buddy Usage Server",
                    "version": "1.0.0",
                },
                "capabilities": {"experimentalApi": False},
            },
        )
        await self._send_notification("initialized")
        self._initialized = True
        self._last_status = "ok"
        self._last_error = None

    async def _send_json(self, message: dict[str, Any]) -> None:
        if self._proc is None or self._proc.stdin is None:
            raise RuntimeError("Processo codex app-server indisponivel")
        raw = (json.dumps(message, separators=(",", ":")) + "\n").encode("utf-8")
        async with self._io_lock:
            self._proc.stdin.write(raw)
            await self._proc.stdin.drain()

    async def _send_request(
        self, method: str, params: dict[str, Any] | None = None
    ) -> dict[str, Any]:
        req_id = self._next_id
        self._next_id += 1

        loop = asyncio.get_running_loop()
        fut: asyncio.Future[dict[str, Any]] = loop.create_future()
        self._pending[req_id] = fut

        payload: dict[str, Any] = {"id": req_id, "method": method}
        if params is not None:
            payload["params"] = params

        try:
            await self._send_json(payload)
            return await asyncio.wait_for(
                fut, timeout=self.settings.request_timeout_seconds
            )
        finally:
            self._pending.pop(req_id, None)

    async def _send_notification(
        self, method: str, params: dict[str, Any] | None = None
    ) -> None:
        payload: dict[str, Any] = {"method": method}
        if params is not None:
            payload["params"] = params
        await self._send_json(payload)

    async def _read_stdout_loop(self) -> None:
        assert self._proc is not None and self._proc.stdout is not None
        try:
            while True:
                line = await self._proc.stdout.readline()
                if not line:
                    break
                text = line.decode("utf-8", errors="ignore").strip()
                if not text:
                    continue
                try:
                    msg = json.loads(text)
                except json.JSONDecodeError:
                    continue
                if not isinstance(msg, dict):
                    continue
                self._handle_message(msg)
        except asyncio.CancelledError:
            return
        except Exception as exc:  # noqa: BLE001
            logger.warning("Erro lendo stdout do codex app-server: %s", exc)
        finally:
            self._initialized = False
            for fut in self._pending.values():
                if not fut.done():
                    fut.set_exception(RuntimeError("Conexao encerrada com codex app-server"))

    async def _read_stderr_loop(self) -> None:
        assert self._proc is not None and self._proc.stderr is not None
        try:
            while True:
                line = await self._proc.stderr.readline()
                if not line:
                    break
                # Never log raw lines that might contain sensitive user data; debug only.
                logger.debug("codex app-server stderr recebido (%d bytes)", len(line))
        except asyncio.CancelledError:
            return

    def _handle_message(self, msg: dict[str, Any]) -> None:
        if "id" in msg and ("result" in msg or "error" in msg):
            req_id = msg.get("id")
            fut = self._pending.get(req_id)
            if fut is not None and not fut.done():
                if "error" in msg and msg["error"] is not None:
                    err = msg["error"]
                    err_msg = (
                        err.get("message", "JSON-RPC error")
                        if isinstance(err, dict)
                        else str(err)
                    )
                    fut.set_exception(RuntimeError(err_msg))
                else:
                    result = msg.get("result")
                    fut.set_result(result if isinstance(result, dict) else {})
            return

        method = msg.get("method")
        params = msg.get("params")
        if not isinstance(method, str) or not isinstance(params, dict):
            return

        if method == "account/rateLimits/updated":
            self._live_rate_limits = params
        elif method == "thread/tokenUsage/updated":
            self.token_tracker.ingest_app_server_notification(params)

    async def get_usage(self, force_refresh: bool = False) -> dict[str, Any]:
        """Return current ChatGPT/Codex usage payload with caching and stale fallback."""
        self.token_tracker.scan_local_sessions()
        now = time.time()

        if (
            not force_refresh
            and self._cached_payload is not None
            and (now - self._cache_ts) < self.settings.cache_ttl_seconds
        ):
            payload = dict(self._cached_payload)
            payload["tokens"] = self.token_tracker.get_summary()
            payload["coding_active"] = self.token_tracker.is_coding_active()
            return payload

        async with self._refresh_lock:
            now = time.time()
            if (
                not force_refresh
                and self._cached_payload is not None
                and (now - self._cache_ts) < self.settings.cache_ttl_seconds
            ):
                payload = dict(self._cached_payload)
                payload["tokens"] = self.token_tracker.get_summary()
                payload["coding_active"] = self.token_tracker.is_coding_active()
                return payload

            return await self._refresh_usage()

    async def _refresh_usage(self) -> dict[str, Any]:
        now_int = int(time.time())
        tokens = self.token_tracker.get_summary(now_ts=now_int)
        coding_active = self.token_tracker.is_coding_active(now_ts=now_int)

        try:
            await self._ensure_process()
            account_resp = await self._send_request("account/read", {})
            rate_limits_resp = await self._send_request("account/rateLimits/read")
            if self._live_rate_limits and not rate_limits_resp:
                rate_limits_resp = self._live_rate_limits

            parsed = extract_limits_and_plan(account_resp, rate_limits_resp)

            if parsed["auth_mode"] is None:
                self._last_status = "auth_required"
                self._last_error = "Conta ChatGPT nao autenticada no Codex"
                await self.stop()
                return self._build_fallback_payload(
                    status="auth_required",
                    tokens=tokens,
                    coding_active=coding_active,
                    now_int=now_int,
                )

            if parsed["auth_mode"] != "chatgpt":
                self._last_status = "non_chatgpt_auth"
                self._last_error = (
                    f"Codex autenticado via '{parsed['auth_mode']}', nao conta ChatGPT"
                )
                return self._build_fallback_payload(
                    status="non_chatgpt_auth",
                    tokens=tokens,
                    coding_active=coding_active,
                    now_int=now_int,
                )

            five_hour = parsed["five_hour"]
            weekly = parsed["weekly"]

            self.db.record_usage_snapshot(
                timestamp=now_int,
                plan=parsed["plan"],
                limit_scope=parsed["limit_scope"],
                limit_name=parsed["limit_name"],
                five_hour_remaining=five_hour["remaining_percent"]
                if five_hour
                else None,
                five_hour_reset_at=five_hour["reset_at"] if five_hour else None,
                five_hour_window_mins=five_hour["window_minutes"]
                if five_hour
                else None,
                weekly_remaining=weekly["remaining_percent"] if weekly else None,
                weekly_reset_at=weekly["reset_at"] if weekly else None,
                weekly_window_mins=weekly["window_minutes"] if weekly else None,
            )

            payload: dict[str, Any] = {
                "provider": "chatgpt",
                "plan": parsed["plan"],
                "online": True,
                "status": "ok",
                "limit_scope": parsed["limit_scope"],
                "limit_name": parsed["limit_name"],
                "coding_active": coding_active,
                "limits": {
                    "five_hour": five_hour,
                    "weekly": weekly,
                },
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
            self._last_status = "codex_missing"
            self._last_error = str(exc)
            return self._build_fallback_payload(
                status="codex_missing",
                tokens=tokens,
                coding_active=coding_active,
                now_int=now_int,
            )
        except Exception as exc:  # noqa: BLE001
            self._last_status = "codex_error"
            self._last_error = str(exc)
            logger.warning("Falha ao consultar codex app-server: %s", exc)
            await self.stop()
            return self._build_fallback_payload(
                status="codex_error",
                tokens=tokens,
                coding_active=coding_active,
                now_int=now_int,
            )

    def _build_fallback_payload(
        self,
        *,
        status: str,
        tokens: dict[str, Any],
        coding_active: bool,
        now_int: int,
    ) -> dict[str, Any]:
        """Return last valid cached or SQLite snapshot marked stale, or nulls if none."""
        if self._cached_payload is not None:
            fallback = dict(self._cached_payload)
            fallback["online"] = False
            fallback["status"] = status
            fallback["stale"] = True
            fallback["tokens"] = tokens
            fallback["coding_active"] = coding_active
            return fallback

        snap = self.db.get_latest_snapshot()
        if snap is not None:
            five_hour = (
                {
                    "remaining_percent": snap["five_hour_remaining"],
                    "reset_at": snap["five_hour_reset_at"],
                    "window_minutes": snap["five_hour_window_mins"],
                }
                if snap["five_hour_remaining"] is not None
                else None
            )
            weekly = (
                {
                    "remaining_percent": snap["weekly_remaining"],
                    "reset_at": snap["weekly_reset_at"],
                    "window_minutes": snap["weekly_window_mins"],
                }
                if snap["weekly_remaining"] is not None
                else None
            )
            return {
                "provider": "chatgpt",
                "plan": snap["plan"],
                "online": False,
                "status": status,
                "limit_scope": snap["limit_scope"],
                "limit_name": snap["limit_name"],
                "coding_active": coding_active,
                "limits": {
                    "five_hour": five_hour,
                    "weekly": weekly,
                },
                "tokens": tokens,
                "updated_at": snap["timestamp"],
                "stale": True,
            }

        return {
            "provider": "chatgpt",
            "plan": None,
            "online": False,
            "status": status,
            "limit_scope": None,
            "limit_name": None,
            "coding_active": coding_active,
            "limits": {
                "five_hour": None,
                "weekly": None,
            },
            "tokens": tokens,
            "updated_at": None,
            "stale": True,
        }

    def health_info(self) -> dict[str, Any]:
        return {
            "codex_running": self._proc is not None and self._proc.returncode is None,
            "codex_initialized": self._initialized,
            "status": self._last_status,
            "last_error": self._last_error,
            "cache_age_seconds": int(time.time() - self._cache_ts)
            if self._cache_ts > 0
            else None,
        }
