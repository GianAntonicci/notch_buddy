from __future__ import annotations

import json
import logging
import time
from datetime import datetime
from pathlib import Path
from typing import Any

from database.database import UsageDatabase

logger = logging.getLogger(__name__)


def _safe_int(value: Any, default: int = 0) -> int:
    try:
        return max(0, int(value))
    except (TypeError, ValueError):
        return default


def _parse_iso_timestamp(value: Any, fallback: int) -> int:
    if isinstance(value, (int, float)):
        return int(value)
    if isinstance(value, str) and value:
        try:
            normalized = value.replace("Z", "+00:00")
            return int(datetime.fromisoformat(normalized).timestamp())
        except ValueError:
            return fallback
    return fallback


class TokenTracker:
    """Tracks local Codex token consumption without double-counting cumulative events."""

    def __init__(
        self,
        db: UsageDatabase,
        timezone: str = "America/Sao_Paulo",
        sessions_dir: Path | None = None,
        active_window_seconds: int = 180,
    ) -> None:
        self.db = db
        self.timezone = timezone
        self.sessions_dir = sessions_dir
        self.active_window_seconds = active_window_seconds
        self._thread_prev_totals: dict[str, dict[str, int]] = {}
        self._file_offsets: dict[str, int] = {}
        self._file_turn_counters: dict[str, int] = {}

    def ingest_app_server_notification(
        self, params: dict[str, Any], timestamp: int | None = None
    ) -> bool:
        """Process a `thread/tokenUsage/updated` notification from codex app-server."""
        thread_id = params.get("threadId")
        turn_id = params.get("turnId")
        token_usage = params.get("tokenUsage")
        if not thread_id or not turn_id or not isinstance(token_usage, dict):
            return False

        ts = int(timestamp if timestamp is not None else time.time())
        model = params.get("model") if isinstance(params.get("model"), str) else None

        last = token_usage.get("last")
        total = token_usage.get("total")

        if isinstance(last, dict):
            breakdown = self._extract_breakdown(last)
            if isinstance(total, dict):
                self._thread_prev_totals[str(thread_id)] = self._extract_breakdown(total)
        elif isinstance(total, dict):
            curr = self._extract_breakdown(total)
            prev = self._thread_prev_totals.get(str(thread_id))
            if prev is None:
                breakdown = curr
            else:
                breakdown = {
                    key: max(0, curr[key] - prev.get(key, 0))
                    for key in curr
                }
            self._thread_prev_totals[str(thread_id)] = curr
        else:
            return False

        if breakdown["total_tokens"] == 0 and (
            breakdown["input_tokens"] > 0 or breakdown["output_tokens"] > 0
        ):
            breakdown["total_tokens"] = (
                breakdown["input_tokens"] + breakdown["output_tokens"]
            )

        if breakdown["total_tokens"] == 0:
            return False

        self.db.record_token_event(
            session_id=str(thread_id),
            turn_id=str(turn_id),
            timestamp=ts,
            model=model,
            input_tokens=breakdown["input_tokens"],
            output_tokens=breakdown["output_tokens"],
            cached_input_tokens=breakdown["cached_input_tokens"],
            reasoning_tokens=breakdown["reasoning_tokens"],
            total_tokens=breakdown["total_tokens"],
            source="app_server",
        )
        return True

    def scan_local_sessions(self) -> int:
        """Incrementally scan local Codex CLI session JSONL rollouts when present."""
        if self.sessions_dir is None or not self.sessions_dir.exists():
            return 0

        ingested = 0
        try:
            jsonl_files = sorted(self.sessions_dir.rglob("*.jsonl"))
        except OSError as exc:
            logger.debug("Nao foi possivel listar sessoes locais do Codex: %s", exc)
            return 0

        for path in jsonl_files:
            key = str(path)
            try:
                size = path.stat().st_size
            except OSError:
                continue

            offset = self._file_offsets.get(key, 0)
            if size < offset:
                offset = 0
            if size == offset:
                continue

            session_id = path.stem
            model_name: str | None = None
            turn_seq = self._file_turn_counters.get(key, 0)

            try:
                with path.open("r", encoding="utf-8", errors="ignore") as fh:
                    fh.seek(offset)
                    for line in fh:
                        line = line.strip()
                        if not line:
                            continue
                        try:
                            entry = json.loads(line)
                        except json.JSONDecodeError:
                            continue

                        if not isinstance(entry, dict):
                            continue

                        payload = entry.get("payload")
                        if not isinstance(payload, dict):
                            continue

                        if entry.get("type") == "session_meta":
                            sid = payload.get("id")
                            if isinstance(sid, str) and sid:
                                session_id = sid
                            continue

                        if entry.get("type") == "turn_context":
                            m = payload.get("model")
                            if isinstance(m, str) and m:
                                model_name = m
                            continue

                        if (
                            entry.get("type") == "event_msg"
                            and payload.get("type") == "token_count"
                        ):
                            info = payload.get("info")
                            if not isinstance(info, dict):
                                continue
                            last_usage = info.get("last_token_usage")
                            if not isinstance(last_usage, dict):
                                continue
                            breakdown = self._extract_breakdown_snake(last_usage)
                            if breakdown["total_tokens"] == 0:
                                continue
                            turn_seq += 1
                            ts = _parse_iso_timestamp(
                                entry.get("timestamp"), int(path.stat().st_mtime)
                            )
                            turn_id = f"jsonl-{turn_seq}"
                            self.db.record_token_event(
                                session_id=session_id,
                                turn_id=turn_id,
                                timestamp=ts,
                                model=model_name,
                                input_tokens=breakdown["input_tokens"],
                                output_tokens=breakdown["output_tokens"],
                                cached_input_tokens=breakdown["cached_input_tokens"],
                                reasoning_tokens=breakdown["reasoning_tokens"],
                                total_tokens=breakdown["total_tokens"],
                                source="codex_jsonl",
                            )
                            ingested += 1
                    self._file_offsets[key] = fh.tell()
                    self._file_turn_counters[key] = turn_seq
            except OSError as exc:
                logger.debug("Erro lendo arquivo de sessao %s: %s", path.name, exc)

        return ingested

    def get_summary(self, now_ts: int | None = None) -> dict[str, Any]:
        return self.db.get_token_summary(self.timezone, now_ts=now_ts)

    def is_coding_active(self, now_ts: int | None = None) -> bool:
        summary = self.get_summary(now_ts=now_ts)
        last_event_at = summary.get("last_event_at")
        if last_event_at is None:
            return False
        current = int(now_ts if now_ts is not None else time.time())
        return 0 <= (current - int(last_event_at)) <= self.active_window_seconds

    @staticmethod
    def _extract_breakdown(data: dict[str, Any]) -> dict[str, int]:
        inp = _safe_int(data.get("inputTokens"))
        out = _safe_int(data.get("outputTokens"))
        cached = _safe_int(data.get("cachedInputTokens"))
        reasoning = _safe_int(data.get("reasoningOutputTokens"))
        total = _safe_int(data.get("totalTokens"))
        if total == 0 and (inp > 0 or out > 0):
            total = inp + out
        return {
            "input_tokens": inp,
            "output_tokens": out,
            "cached_input_tokens": cached,
            "reasoning_tokens": reasoning,
            "total_tokens": total,
        }

    @staticmethod
    def _extract_breakdown_snake(data: dict[str, Any]) -> dict[str, int]:
        inp = _safe_int(data.get("input_tokens"))
        out = _safe_int(data.get("output_tokens"))
        cached = _safe_int(data.get("cached_input_tokens"))
        reasoning = _safe_int(data.get("reasoning_output_tokens"))
        total = _safe_int(data.get("total_tokens"))
        if total == 0 and (inp > 0 or out > 0):
            total = inp + out
        return {
            "input_tokens": inp,
            "output_tokens": out,
            "cached_input_tokens": cached,
            "reasoning_tokens": reasoning,
            "total_tokens": total,
        }
