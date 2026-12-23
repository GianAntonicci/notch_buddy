import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from services.codex_service import (
    compute_remaining_percent,
    extract_limits_and_plan,
    format_plan_name,
)


def test_compute_remaining_percent_clamping_and_invalid():
    assert compute_remaining_percent(32) == 68
    assert compute_remaining_percent(0) == 100
    assert compute_remaining_percent(100) == 0
    assert compute_remaining_percent(120) == 0
    assert compute_remaining_percent(-5) == 100
    assert compute_remaining_percent(None) is None
    assert compute_remaining_percent(True) is None
    assert compute_remaining_percent("bad") is None


def test_extract_limits_by_duration_regardless_of_primary_secondary_order():
    # Note: codex app-server returns requiresOpenaiAuth=True even when authenticated
    # with ChatGPT; authentication presence is indicated by account != None.
    account_resp = {
        "requiresOpenaiAuth": True,
        "account": {
            "type": "chatgpt",
            "email": "user@example.com",
            "planType": "plus",
        },
    }
    # Deliberately put weekly in primary and 5-hour in secondary to ensure
    # classification relies on windowDurationMins rather than slot name.
    rate_limits_resp = {
        "rateLimits": {},
        "rateLimitsByLimitId": {
            "codex": {
                "limitId": "codex",
                "limitName": "Codex",
                "planType": "plus",
                "primary": {
                    "usedPercent": 57,
                    "windowDurationMins": 10080,
                    "resetsAt": 1798416000,
                },
                "secondary": {
                    "usedPercent": 32,
                    "windowDurationMins": 300,
                    "resetsAt": 1797984000,
                },
            }
        },
    }

    parsed = extract_limits_and_plan(account_resp, rate_limits_resp)
    assert parsed["plan"] == "Plus"
    assert parsed["auth_mode"] == "chatgpt"
    assert parsed["limit_scope"] == "codex"
    assert parsed["five_hour"] == {
        "remaining_percent": 68,
        "reset_at": 1797984000,
        "window_minutes": 300,
    }
    assert parsed["weekly"] == {
        "remaining_percent": 43,
        "reset_at": 1798416000,
        "window_minutes": 10080,
    }


def test_extract_limits_handles_incomplete_and_missing_windows():
    account_resp = {
        "requiresOpenaiAuth": False,
        "account": {"type": "chatgpt", "planType": "pro"},
    }
    rate_limits_resp = {
        "rateLimits": {
            "limitId": "codex",
            "primary": {
                "usedPercent": 20,
                "windowDurationMins": 300,
                "resetsAt": None,
            },
            "secondary": None,
        }
    }

    parsed = extract_limits_and_plan(account_resp, rate_limits_resp)
    assert parsed["plan"] == "Pro"
    assert parsed["five_hour"] == {
        "remaining_percent": 80,
        "reset_at": None,
        "window_minutes": 300,
    }
    assert parsed["weekly"] is None


def test_format_plan_name():
    assert format_plan_name("plus") == "Plus"
    assert format_plan_name("prolite") == "Pro Lite"
    assert format_plan_name("unknown") is None
    assert format_plan_name(None) is None
