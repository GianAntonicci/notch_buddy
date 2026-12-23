import json
import sys
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from database.database import UsageDatabase
from services.token_tracker import TokenTracker


def test_incremental_and_deduplicated_token_tracking(tmp_path):
    db_file = tmp_path / "usage.db"
    db = UsageDatabase(db_file)
    tracker = TokenTracker(db=db, timezone="America/Sao_Paulo")

    tz = ZoneInfo("America/Sao_Paulo")
    ts = int(datetime(2026, 12, 22, 14, 0, tzinfo=tz).timestamp())

    # Turn 1 fires twice with the same (threadId, turnId); second event updates
    # final counts. Must NOT double-count, and cached/reasoning must NOT inflate total.
    notif1 = {
        "threadId": "thr-1",
        "turnId": "turn-1",
        "tokenUsage": {
            "last": {
                "inputTokens": 1000,
                "outputTokens": 200,
                "cachedInputTokens": 400,
                "reasoningOutputTokens": 80,
                "totalTokens": 1200,
            },
            "total": {
                "inputTokens": 1000,
                "outputTokens": 200,
                "cachedInputTokens": 400,
                "reasoningOutputTokens": 80,
                "totalTokens": 1200,
            },
        },
    }
    assert tracker.ingest_app_server_notification(notif1, timestamp=ts)
    assert tracker.ingest_app_server_notification(notif1, timestamp=ts + 1)

    # Turn 2 uses cumulative-only payload (no `last` field) -> delta must be computed.
    notif2 = {
        "threadId": "thr-1",
        "turnId": "turn-2",
        "tokenUsage": {
            "total": {
                "inputTokens": 1500,
                "outputTokens": 500,
                "cachedInputTokens": 600,
                "reasoningOutputTokens": 130,
                "totalTokens": 2000,
            }
        },
    }
    assert tracker.ingest_app_server_notification(notif2, timestamp=ts + 10)

    summary = tracker.get_summary(now_ts=ts + 20)
    assert summary["today"] == 2000
    assert summary["today_input"] == 1500
    assert summary["today_output"] == 500
    assert summary["today_cached"] == 600
    assert summary["today_reasoning"] == 130
    assert summary["scope"] == "local"

    # Persistence across restart
    db.close()
    db_reopened = UsageDatabase(db_file)
    reopened_summary = db_reopened.get_token_summary(
        "America/Sao_Paulo", now_ts=ts + 30
    )
    assert reopened_summary["today"] == 2000
    db_reopened.close()


def test_day_and_week_rollover_in_sao_paulo_timezone():
    db = UsageDatabase(":memory:")
    tracker = TokenTracker(db=db, timezone="America/Sao_Paulo")
    tz = ZoneInfo("America/Sao_Paulo")

    # Sunday 2026-12-20 23:50 BRT (previous ISO week)
    sun_ts = int(datetime(2026, 12, 20, 23, 50, tzinfo=tz).timestamp())
    # Monday 2026-12-21 10:00 BRT (current ISO week, yesterday)
    mon_ts = int(datetime(2026, 12, 21, 10, 0, tzinfo=tz).timestamp())
    # Tuesday 2026-12-22 00:05 BRT (today)
    tue_ts = int(datetime(2026, 12, 22, 0, 5, tzinfo=tz).timestamp())

    db.record_token_event(
        session_id="s1",
        turn_id="t1",
        timestamp=sun_ts,
        model="gpt-5",
        input_tokens=500,
        output_tokens=100,
        cached_input_tokens=0,
        reasoning_tokens=0,
        total_tokens=600,
    )
    db.record_token_event(
        session_id="s1",
        turn_id="t2",
        timestamp=mon_ts,
        model="gpt-5",
        input_tokens=1000,
        output_tokens=200,
        cached_input_tokens=0,
        reasoning_tokens=0,
        total_tokens=1200,
    )
    db.record_token_event(
        session_id="s1",
        turn_id="t3",
        timestamp=tue_ts,
        model="gpt-5",
        input_tokens=300,
        output_tokens=50,
        cached_input_tokens=0,
        reasoning_tokens=0,
        total_tokens=350,
    )

    now_ts = int(datetime(2026, 12, 22, 12, 0, tzinfo=tz).timestamp())
    summary = tracker.get_summary(now_ts=now_ts)
    assert summary["today"] == 350
    assert summary["week"] == 1550  # Monday + Tuesday only; Sunday excluded!
    db.close()


def test_scan_local_codex_jsonl_sessions_incrementally(tmp_path):
    sessions_dir = tmp_path / "sessions" / "2026" / "12" / "22"
    sessions_dir.mkdir(parents=True)
    rollout = sessions_dir / "rollout-demo.jsonl"

    tz = ZoneInfo("America/Sao_Paulo")
    iso_ts = datetime(2026, 12, 22, 15, 0, tzinfo=tz).isoformat()
    lines = [
        json.dumps({"type": "session_meta", "payload": {"id": "sess-abc"}}),
        json.dumps({"type": "turn_context", "payload": {"model": "gpt-5-codex"}}),
        json.dumps(
            {
                "type": "event_msg",
                "timestamp": iso_ts,
                "payload": {
                    "type": "token_count",
                    "info": {
                        "last_token_usage": {
                            "input_tokens": 2500,
                            "output_tokens": 500,
                            "cached_input_tokens": 1000,
                            "reasoning_output_tokens": 150,
                            "total_tokens": 3000,
                        }
                    },
                },
            }
        ),
    ]
    rollout.write_text("\n".join(lines) + "\n", encoding="utf-8")

    db = UsageDatabase(":memory:")
    tracker = TokenTracker(
        db=db, timezone="America/Sao_Paulo", sessions_dir=tmp_path / "sessions"
    )
    assert tracker.scan_local_sessions() == 1
    # Re-scanning with no new lines ingests 0 and keeps totals exact.
    assert tracker.scan_local_sessions() == 0

    now_ts = int(datetime(2026, 12, 22, 15, 1, tzinfo=tz).timestamp())
    summary = tracker.get_summary(now_ts=now_ts)
    assert summary["today"] == 3000
    assert tracker.is_coding_active(now_ts=now_ts) is True
    assert tracker.is_coding_active(now_ts=now_ts + 500) is False
    db.close()
