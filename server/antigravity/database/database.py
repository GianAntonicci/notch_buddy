from __future__ import annotations

import json
import sqlite3
import threading
from datetime import datetime, timedelta
from pathlib import Path
from typing import Any
from zoneinfo import ZoneInfo


class AntigravityDatabase:
    """Thread-safe SQLite store for local Antigravity/Gemini token events and quota snapshots."""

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
                    provider TEXT NOT NULL DEFAULT 'antigravity',
                    model TEXT,
                    quota_group TEXT,
                    input_tokens INTEGER NOT NULL DEFAULT 0,
                    output_tokens INTEGER NOT NULL DEFAULT 0,
                    cached_input_tokens INTEGER NOT NULL DEFAULT 0,
                    reasoning_tokens INTEGER NOT NULL DEFAULT 0,
                    total_tokens INTEGER NOT NULL DEFAULT 0,
                    UNIQUE(session_id, turn_id)
                );

                CREATE INDEX IF NOT EXISTS idx_ag_token_events_timestamp
                    ON token_events(timestamp);

                CREATE TABLE IF NOT EXISTS quota_snapshots (
                    id INTEGER PRIMARY KEY AUTOINCREMENT,
                    timestamp INTEGER NOT NULL,
                    plan TEXT,
                    credits_json TEXT,
                    groups_json TEXT NOT NULL
                );

                CREATE INDEX IF NOT EXISTS idx_ag_quota_snapshots_timestamp
                    ON quota_snapshots(timestamp);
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
        provider: str = "antigravity",
        model: str | None = None,
        quota_group: str | None = None,
        input_tokens: int = 0,
        output_tokens: int = 0,
        cached_input_tokens: int = 0,
        reasoning_tokens: int = 0,
        total_tokens: int = 0,
    ) -> None:
        """Persist turn token usage idempotently without storing conversation content."""
        with self._lock:
            self._conn.execute(
                """
                INSERT INTO token_events (
                    session_id, turn_id, timestamp, provider, model, quota_group,
                    input_tokens, output_tokens, cached_input_tokens,
                    reasoning_tokens, total_tokens
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                ON CONFLICT(session_id, turn_id) DO UPDATE SET
                    timestamp = MAX(token_events.timestamp, excluded.timestamp),
                    provider = excluded.provider,
                    model = COALESCE(excluded.model, token_events.model),
                    quota_group = COALESCE(excluded.quota_group, token_events.quota_group),
                    input_tokens = MAX(token_events.input_tokens, excluded.input_tokens),
                    output_tokens = MAX(token_events.output_tokens, excluded.output_tokens),
                    cached_input_tokens = MAX(
                        token_events.cached_input_tokens, excluded.cached_input_tokens
                    ),
                    reasoning_tokens = MAX(
                        token_events.reasoning_tokens, excluded.reasoning_tokens
                    ),
                    total_tokens = MAX(token_events.total_tokens, excluded.total_tokens)
                """,
                (
                    session_id,
                    turn_id,
                    int(timestamp),
                    provider,
                    model,
                    quota_group,
                    max(0, int(input_tokens)),
                    max(0, int(output_tokens)),
                    max(0, int(cached_input_tokens)),
                    max(0, int(reasoning_tokens)),
                    max(0, int(total_tokens)),
                ),
            )
            self._conn.commit()

    def get_token_summary(
        self, tz_name: str = "America/Sao_Paulo", now_ts: int | None = None
    ) -> dict[str, Any]:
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

            by_model_rows = self._conn.execute(
                """
                SELECT provider, COALESCE(model, 'desconhecido') AS model,
                       COALESCE(SUM(total_tokens), 0) AS total
                FROM token_events
                WHERE timestamp >= ?
                GROUP BY provider, COALESCE(model, 'desconhecido')
                ORDER BY total DESC
                """,
                (week_start_ts,),
            ).fetchall()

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
            "by_model_week": [dict(r) for r in by_model_rows],
            "last_event_at": int(last_row["last_ts"])
            if last_row and last_row["last_ts"] is not None
            else None,
            "scope": "local",
        }

    def record_quota_snapshot(
        self,
        *,
        timestamp: int,
        plan: str | None,
        credits: dict[str, Any] | None,
        groups: list[dict[str, Any]],
    ) -> None:
        with self._lock:
            self._conn.execute(
                """
                INSERT INTO quota_snapshots (timestamp, plan, credits_json, groups_json)
                VALUES (?, ?, ?, ?)
                """,
                (
                    int(timestamp),
                    plan,
                    json.dumps(credits) if credits is not None else None,
                    json.dumps(groups),
                ),
            )
            self._conn.commit()

    def get_latest_quota_snapshot(self) -> dict[str, Any] | None:
        with self._lock:
            row = self._conn.execute(
                "SELECT * FROM quota_snapshots ORDER BY timestamp DESC, id DESC LIMIT 1"
            ).fetchone()
        if row is None:
            return None
        return {
            "timestamp": int(row["timestamp"]),
            "plan": row["plan"],
            "credits": json.loads(row["credits_json"])
            if row["credits_json"]
            else None,
            "groups": json.loads(row["groups_json"]),
        }

    def get_history(self, limit: int = 50) -> dict[str, list[dict[str, Any]]]:
        safe_limit = max(1, min(int(limit), 500))
        with self._lock:
            snaps = self._conn.execute(
                "SELECT id, timestamp, plan, credits_json, groups_json "
                "FROM quota_snapshots ORDER BY timestamp DESC, id DESC LIMIT ?",
                (safe_limit,),
            ).fetchall()
            events = self._conn.execute(
                """
                SELECT session_id, turn_id, timestamp, provider, model, quota_group,
                       input_tokens, output_tokens, cached_input_tokens,
                       reasoning_tokens, total_tokens
                FROM token_events
                ORDER BY timestamp DESC, id DESC
                LIMIT ?
                """,
                (safe_limit,),
            ).fetchall()
        parsed_snaps = [
            {
                "id": int(r["id"]),
                "timestamp": int(r["timestamp"]),
                "plan": r["plan"],
                "credits": json.loads(r["credits_json"])
                if r["credits_json"]
                else None,
                "groups": json.loads(r["groups_json"]),
            }
            for r in snaps
        ]
        return {
            "snapshots": parsed_snaps,
            "token_events": [dict(r) for r in events],
        }

    def health_check(self) -> bool:
        try:
            with self._lock:
                self._conn.execute("SELECT 1").fetchone()
            return True
        except sqlite3.Error:
            return False
