from __future__ import annotations

import sqlite3
import threading
import time
from datetime import datetime, timedelta
from pathlib import Path
from typing import Any
from zoneinfo import ZoneInfo


class UsageDatabase:
    """Thread-safe SQLite store for local Codex token events and rate-limit snapshots."""

    def __init__(self, db_path: Path | str) -> None:
        self.db_path = Path(db_path)
        if str(self.db_path) != ":memory:":
            self.db_path.parent.mkdir(parents=True, exist_ok=True)
        self._lock = threading.Lock()
        self._conn = sqlite3.connect(
            str(self.db_path), check_same_thread=False, timeout=10.0
        )
        self._conn.row_factory = sqlite3.Row
        self._init_schema()

    def _init_schema(self) -> None:
        with self._lock:
            self._conn.execute("PRAGMA journal_mode=WAL;")
            self._conn.execute("PRAGMA synchronous=NORMAL;")
            self._conn.executescript(
                """
                CREATE TABLE IF NOT EXISTS token_events (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    session_id TEXT NOT NULL,
                    turn_id TEXT NOT NULL,
                    timestamp INTEGER NOT NULL,
                    model TEXT,
                    input_tokens INTEGER NOT NULL DEFAULT 0,
                    output_tokens INTEGER NOT NULL DEFAULT 0,
                    cached_input_tokens INTEGER NOT NULL DEFAULT 0,
                    reasoning_tokens INTEGER NOT NULL DEFAULT 0,
                    total_tokens INTEGER NOT NULL DEFAULT 0,
                    source TEXT NOT NULL DEFAULT 'app_server',
                    UNIQUE(session_id, turn_id)
                );

                CREATE INDEX IF NOT EXISTS idx_token_events_timestamp
                    ON token_events(timestamp);

                CREATE TABLE IF NOT EXISTS usage_snapshots (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    timestamp INTEGER NOT NULL,
                    plan TEXT,
                    limit_scope TEXT,
                    limit_name TEXT,
                    five_hour_remaining INTEGER,
                    five_hour_reset_at INTEGER,
                    five_hour_window_mins INTEGER,
                    weekly_remaining INTEGER,
                    weekly_reset_at INTEGER,
                    weekly_window_mins INTEGER
                );

                CREATE INDEX IF NOT EXISTS idx_usage_snapshots_timestamp
                    ON usage_snapshots(timestamp);
                """
            )
            self._conn.commit()

    def close(self) -> None:
        with self._lock:
            self._conn.close()

    def record_token_event(
        self,
        *,
        session_id: str,
        turn_id: str,
        timestamp: int,
        model: str | None,
        input_tokens: int,
        output_tokens: int,
        cached_input_tokens: int,
        reasoning_tokens: int,
        total_tokens: int,
        source: str = "app_server",
    ) -> None:
        """Insert or update a turn's token usage without double-counting."""
        with self._lock:
            self._conn.execute(
                """
                INSERT INTO token_events (
                    session_id, turn_id, timestamp, model,
                    input_tokens, output_tokens, cached_input_tokens,
                    reasoning_tokens, total_tokens, source
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(session_id, turn_id) DO UPDATE SET
                    timestamp = MAX(token_events.timestamp, excluded.timestamp),
                    model = COALESCE(excluded.model, token_events.model),
                    input_tokens = MAX(token_events.input_tokens, excluded.input_tokens),
                    output_tokens = MAX(token_events.output_tokens, excluded.output_tokens),
                    cached_input_tokens = MAX(
                        token_events.cached_input_tokens, excluded.cached_input_tokens
                    ),
                    reasoning_tokens = MAX(
                        token_events.reasoning_tokens, excluded.reasoning_tokens
                    ),
                    total_tokens = MAX(token_events.total_tokens, excluded.total_tokens),
                    source = excluded.source
                """,
                (
                    session_id,
                    turn_id,
                    int(timestamp),
                    model,
                    max(0, int(input_tokens)),
                    max(0, int(output_tokens)),
                    max(0, int(cached_input_tokens)),
                    max(0, int(reasoning_tokens)),
                    max(0, int(total_tokens)),
                    source,
                ),
            )
            self._conn.commit()

    def get_token_summary(
        self, tz_name: str = "America/Sao_Paulo", now_ts: int | None = None
    ) -> dict[str, Any]:
        """Compute today (since 00:00 local) and weekly (since Monday 00:00 local) token totals."""
        tz = ZoneInfo(tz_name)
        now_dt = (
            datetime.fromtimestamp(now_ts, tz=tz)
            if now_ts is not None
            else datetime.now(tz=tz)
        )
        day_start = now_dt.replace(hour=0, minute=0, second=0, microsecond=0)
        week_start = day_start - timedelta(days=day_start.weekday())
        day_start_ts = int(day_start.timestamp())
        week_start_ts = int(week_start.timestamp())

        with self._lock:
            today_row = self._conn.execute(
                """
                SELECT
                    COALESCE(SUM(total_tokens), 0) AS total,
                    COALESCE(SUM(input_tokens), 0) AS input_tokens,
                    COALESCE(SUM(output_tokens), 0) AS output_tokens,
                    COALESCE(SUM(cached_input_tokens), 0) AS cached_input_tokens,
                    COALESCE(SUM(reasoning_tokens), 0) AS reasoning_tokens
                FROM token_events
                WHERE timestamp >= ?
                """,
                (day_start_ts,),
            ).fetchone()

            week_row = self._conn.execute(
                """
                SELECT
                    COALESCE(SUM(total_tokens), 0) AS total,
                    COALESCE(SUM(input_tokens), 0) AS input_tokens,
                    COALESCE(SUM(output_tokens), 0) AS output_tokens,
                    COALESCE(SUM(cached_input_tokens), 0) AS cached_input_tokens,
                    COALESCE(SUM(reasoning_tokens), 0) AS reasoning_tokens
                FROM token_events
                WHERE timestamp >= ?
                """,
                (week_start_ts,),
            ).fetchone()

            last_row = self._conn.execute(
                "SELECT MAX(timestamp) AS last_ts FROM token_events"
            ).fetchone()

        return {
            "today": int(today_row["total"]),
            "week": int(week_row["total"]),
            "today_input": int(today_row["input_tokens"]),
            "today_output": int(today_row["output_tokens"]),
            "today_cached": int(today_row["cached_input_tokens"]),
            "today_reasoning": int(today_row["reasoning_tokens"]),
            "week_input": int(week_row["input_tokens"]),
            "week_output": int(week_row["output_tokens"]),
            "week_cached": int(week_row["cached_input_tokens"]),
            "week_reasoning": int(week_row["reasoning_tokens"]),
            "last_event_at": int(last_row["last_ts"])
            if last_row and last_row["last_ts"] is not None
            else None,
            "scope": "local",
        }

    def record_usage_snapshot(
        self,
        *,
        timestamp: int,
        plan: str | None,
        limit_scope: str | None,
        limit_name: str | None,
        five_hour_remaining: int | None,
        five_hour_reset_at: int | None,
        five_hour_window_mins: int | None,
        weekly_remaining: int | None,
        weekly_reset_at: int | None,
        weekly_window_mins: int | None,
    ) -> None:
        with self._lock:
            self._conn.execute(
                """
                INSERT INTO usage_snapshots (
                    timestamp, plan, limit_scope, limit_name,
                    five_hour_remaining, five_hour_reset_at, five_hour_window_mins,
                    weekly_remaining, weekly_reset_at, weekly_window_mins
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (
                    int(timestamp),
                    plan,
                    limit_scope,
                    limit_name,
                    five_hour_remaining,
                    five_hour_reset_at,
                    five_hour_window_mins,
                    weekly_remaining,
                    weekly_reset_at,
                    weekly_window_mins,
                ),
            )
            self._conn.commit()

    def get_latest_snapshot(self) -> dict[str, Any] | None:
        with self._lock:
            row = self._conn.execute(
                "SELECT * FROM usage_snapshots ORDER BY timestamp DESC, id DESC LIMIT 1"
            ).fetchone()
        return dict(row) if row is not None else None

    def get_history(self, limit: int = 50) -> dict[str, list[dict[str, Any]]]:
        safe_limit = max(1, min(int(limit), 500))
        with self._lock:
            snaps = self._conn.execute(
                "SELECT * FROM usage_snapshots ORDER BY timestamp DESC, id DESC LIMIT ?",
                (safe_limit,),
            ).fetchall()
            events = self._conn.execute(
                """
                SELECT session_id, turn_id, timestamp, model,
                       input_tokens, output_tokens, cached_input_tokens,
                       reasoning_tokens, total_tokens, source
                FROM token_events
                ORDER BY timestamp DESC, id DESC
                LIMIT ?
                """,
                (safe_limit,),
            ).fetchall()
        return {
            "snapshots": [dict(r) for r in snaps],
            "token_events": [dict(r) for r in events],
        }

    def health_check(self) -> bool:
        try:
            with self._lock:
                self._conn.execute("SELECT 1").fetchone()
            return True
        except sqlite3.Error:
            return False


def now_epoch() -> int:
    return int(time.time())
