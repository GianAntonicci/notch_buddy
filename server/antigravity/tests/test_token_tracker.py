import json
import sys
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from database.database import AntigravityDatabase
from services.token_tracker import TokenTracker


def test_incremental_cumulative_and_deduplicated_tokens(tmp_path):
    db_file = tmp_path / "ag.db"
    db = AntigravityDatabase(db_file)
    tracker = TokenTracker(db=db, timezone="America/Sao_Paulo")
    tz = ZoneInfo("America/Sao_Paulo")
    ts = int(datetime(2026, 12, 22, 16, 0, tzinfo=tz).timestamp())

    # Duplicate incremental turn event -> must not double-count
    ev1 = {
        "session_id": "conv-1",
        "turn_id": "t-1",
        "provider": "antigravity",
        "model": "Gemini Pro",
        "quota_group": "gemini-models",
        "usage": {
            "input_tokens": 2000,
            "output_tokens": 500,
            "cache_read_tokens": 800,
            "thinking_tokens": 120,
            "total_tokens": 2500,
        },
    }
    assert tracker.ingest_event(ev1, timestamp=ts)
    assert tracker.ingest_event(ev1, timestamp=ts + 2)

    # Cumulative event on same session -> delta only
    ev2 = {
        "session_id": "conv-2",
        "turn_id": "t-1",
        "provider": "antigravity",
        "model": "Gemini Flash",
        "cumulative": True,
        "state": "thinking",
        "usage": {"input_tokens": 1000, "output_tokens": 200, "total_tokens": 1200},
    }
    ev3 = {
        "session_id": "conv-2",
        "turn_id": "t-2",
        "provider": "antigravity",
        "model": "Gemini Flash",
        "cumulative": True,
        "usage": {"input_tokens": 1800, "output_tokens": 400, "total_tokens": 2200},
    }
    assert tracker.ingest_event(ev2, timestamp=ts + 5)
    assert tracker.ingest_event(ev3, timestamp=ts + 10)

    summary = tracker.get_summary(now_ts=ts + 15)
    assert summary["today"] == 4700
    assert summary["today_input"] == 3800
    assert summary["today_output"] == 900
    assert summary["today_cached"] == 800
    assert summary["today_reasoning"] == 120
    assert summary["scope"] == "local"
    assert tracker.is_coding_active(now_ts=ts + 20) is True
    assert tracker.is_task_processing(now_ts=ts + 20) is True

    # Persistence after reopen
    db.close()
    db2 = AntigravityDatabase(db_file)
    assert db2.get_token_summary("America/Sao_Paulo", now_ts=ts + 30)["today"] == 4700
    db2.close()


def test_day_and_week_rollover_sao_paulo():
    db = AntigravityDatabase(":memory:")
    tracker = TokenTracker(db=db, timezone="America/Sao_Paulo")
    tz = ZoneInfo("America/Sao_Paulo")

    sun_ts = int(datetime(2026, 12, 20, 23, 55, tzinfo=tz).timestamp())
    mon_ts = int(datetime(2026, 12, 21, 9, 0, tzinfo=tz).timestamp())
    tue_ts = int(datetime(2026, 12, 22, 0, 10, tzinfo=tz).timestamp())

    db.record_token_event(
        session_id="s", turn_id="1", timestamp=sun_ts, total_tokens=1000
    )
    db.record_token_event(
        session_id="s", turn_id="2", timestamp=mon_ts, total_tokens=2000
    )
    db.record_token_event(
        session_id="s", turn_id="3", timestamp=tue_ts, total_tokens=500
    )

    now_ts = int(datetime(2026, 12, 22, 12, 0, tzinfo=tz).timestamp())
    summary = tracker.get_summary(now_ts=now_ts)
    assert summary["today"] == 500
    assert summary["week"] == 2500
    db.close()


def test_telemetry_jsonl_incremental_scan(tmp_path):
    tel_file = tmp_path / "telemetry.jsonl"
    tz = ZoneInfo("America/Sao_Paulo")
    ts = int(datetime(2026, 12, 22, 18, 0, tzinfo=tz).timestamp())
    tel_file.write_text(
        json.dumps(
            {
                "session_id": "hook-1",
                "turn_id": "turn-1",
                "timestamp": ts,
                "model": "Gemini Pro",
                "usage": {"input_tokens": 900, "output_tokens": 100, "total_tokens": 1000},
            }
        )
        + "\n",
        encoding="utf-8",
    )

    db = AntigravityDatabase(":memory:")
    tracker = TokenTracker(db=db, telemetry_file=tel_file)
    assert tracker.scan_telemetry_file() == 1
    assert tracker.scan_telemetry_file() == 0
    assert tracker.get_summary(now_ts=ts + 10)["today"] == 1000
    db.close()
