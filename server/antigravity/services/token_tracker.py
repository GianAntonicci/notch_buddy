from __future__ import annotations

import json
import logging
import time
from datetime import datetime
from pathlib import Path
from typing import Any

from database.database import AntigravityDatabase

logger = logging.getLogger(__name__)


def _safe_int(value: Any, default: int = 0) -> int:
    try:
        return max(0, int(value))
    except (TypeError, ValueError):
        return default


def _parse_timestamp(value: Any, fallback: int) -> int:
    if isinstance(value, (int, float)):
        return int(value)
    if isinstance(value, str) and value:
        try:
            return int(datetime.fromisoformat(value.replace("Z", "+00:00")).timestamp())
        except ValueError:
            return fallback
    return fallback


class TokenTracker:
    """Tracks local Antigravity/Gemini token telemetry without double-counting."""

    def __init__(
        self,
        db: AntigravityDatabase,
        timezone: str = "America/Sao_Paulo",
        telemetry_file: Path | None = None,
        active_window_seconds: int = 180,
    ) -> None:
        self.db = db
        self.timezone = timezone
        self.telemetry_file = telemetry_file
        self.active_window_seconds = active_window_seconds
        self._session_prev_totals: dict[str, dict[str, int]] = {}
        self._file_offset: int = 0
        self._last_task_processing_ts: int | None = None

    def ingest_event(
        self, event: dict[str, Any], timestamp: int | None = None
    ) -> bool:
        """Ingest a structured local telemetry event (incremental or cumulative).

        Never reads or stores prompt/response text; only numeric token metrics.
        """
        session_id = str(
            event.get("session_id")
            or event.get("conversation_id")
            or event.get("thread_id")
            or ""
        ).strip()
        turn_id = str(event.get("turn_id") or "").strip()
        if not session_id or not turn_id:
            return False

        ts = _parse_timestamp(
            event.get("timestamp"), int(timestamp if timestamp is not None else time.time())
        )
        provider = str(event.get("provider") or "antigravity").strip() or "antigravity"
        model = event.get("model") if isinstance(event.get("model"), str) else None
        quota_group = (
            event.get("quota_group")
            if isinstance(event.get("quota_group"), str)
            else None
        )

        if event.get("state") in ("thinking", "processing", "running"):
            self._last_task_processing_ts = ts

        usage = event.get("usage") if isinstance(event.get("usage"), dict) else event
        is_cumulative = bool(event.get("cumulative", False))

        inp = _safe_int(usage.get("input_tokens"))
        out = _safe_int(usage.get("output_tokens"))
        cached = _safe_int(
            usage.get("cache_read_tokens", usage.get("cached_input_tokens"))
        )
        reasoning = _safe_int(
            usage.get("thinking_tokens", usage.get("reasoning_tokens"))
        )
        total = _safe_int(usage.get("total_tokens"))
        if total == 0 and (inp > 0 or out > 0):
            total = inp + out

        curr = {
            "input_tokens": inp,
            "output_tokens": out,
            "cached_input_tokens": cached,
            "reasoning_tokens": reasoning,
            "total_tokens": total,
        }

        if is_cumulative:
            prev = self._session_prev_totals.get(session_id)
            if prev is None:
                delta = curr
            else:
                delta = {k: max(0, curr[k] - prev.get(k, 0)) for k in curr}
            self._session_prev_totals[session_id] = curr
        else:
            delta = curr

        if delta["total_tokens"] == 0:
            return False

        self.db.record_token_event(
            session_id=session_id,
            turn_id=turn_id,
            timestamp=ts,
            provider=provider,
            model=model,
            quota_group=quota_group,
            input_tokens=delta["input_tokens"],
            output_tokens=delta["output_tokens"],
            cached_input_tokens=delta["cached_input_tokens"],
            reasoning_tokens=delta["reasoning_tokens"],
            total_tokens=delta["total_tokens"],
        )
        return True

    def scan_telemetry_file(self) -> int:
        """Incrementally read authorized local JSONL telemetry file when configured."""
        if self.telemetry_file is None or not self.telemetry_file.exists():
            return 0
        try:
            size = self.telemetry_file.stat().st_size
        except OSError:
            return 0

        if size < self._file_offset:
            self._file_offset = 0
        if size == self._file_offset:
            return 0

        ingested = 0
        try:
            with self.telemetry_file.open("r", encoding="utf-8", errors="ignore") as fh:
                fh.seek(self._file_offset)
                for line in fh:
                    line = line.strip()
                    if not line:
                        continue
                    try:
                        data = json.loads(line)
                    except json.JSONDecodeError:
                        continue
                    if isinstance(data, dict) and self.ingest_event(data):
                        ingested += 1
                self._file_offset = fh.tell()
        except OSError as exc:
            logger.debug("Erro ao ler arquivo de telemetria local: %s", exc)
        return ingested

    def get_summary(self, now_ts: int | None = None) -> dict[str, Any]:
        return self.db.get_token_summary(self.timezone, now_ts=now_ts)

    def is_coding_active(self, now_ts: int | None = None) -> bool:
        summary = self.get_summary(now_ts=now_ts)
        last_ts = summary.get("last_event_at")
        if last_ts is None:
            return False
        current = int(now_ts if now_ts is not None else time.time())
        return 0 <= (current - int(last_ts)) <= self.active_window_seconds

    def is_task_processing(self, now_ts: int | None = None) -> bool:
        if self._last_task_processing_ts is None:
            return False
        current = int(now_ts if now_ts is not None else time.time())
        return 0 <= (current - self._last_task_processing_ts) <= 30
