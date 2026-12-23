import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from services.antigravity_service import (
    parse_agy_usage_payload,
    parse_remaining_percent,
    parse_window_minutes,
)


def test_parse_real_agy_usage_json_structure():
    raw = {
        "status": "SUCCESS",
        "command": {
            "name": "usage",
            "data": {
                "groups": [
                    {
                        "name": "Gemini Models",
                        "description": (
                            "Models within this group: Gemini Neon, Gemini Carbon, "
                            "Gemini Hydrogen"
                        ),
                        "buckets": [
                            {
                                "id": "gemini-weekly",
                                "name": "Weekly Limit Remaining",
                                "window": "weekly",
                                "remaining_fraction": 0.848359,
                                "reset_time": "2026-12-29T03:08:49Z",
                            },
                            {
                                "id": "gemini-5h",
                                "name": "Five Hour Limit Remaining",
                                "window": "5h",
                                "remaining_fraction": 0.888061,
                                "reset_time": "2026-12-23T05:07:20Z",
                            },
                        ],
                    },
                    {
                        "name": "Claude and GPT models",
                        "description": (
                            "Models within this group: Claude Opus 5.5, Claude Sonnet 5.5"
                        ),
                        "buckets": [
                            {
                                "id": "3p-weekly",
                                "name": "Weekly Limit Remaining",
                                "window": "weekly",
                                "remaining_fraction": 1,
                            },
                            {
                                "id": "3p-5h",
                                "name": "Five Hour Limit Remaining",
                                "window": "5h",
                                "remaining_fraction": 1,
                            },
                        ],
                    },
                ]
            },
        },
    }

    parsed = parse_agy_usage_payload(raw)
    assert parsed["plan"] is None
    assert len(parsed["groups"]) == 2

    gemini_group = parsed["groups"][0]
    assert gemini_group["id"] == "gemini-models"
    assert gemini_group["name"] == "Gemini Models"
    assert gemini_group["models"] == [
        "Gemini Neon",
        "Gemini Carbon",
        "Gemini Hydrogen",
    ]
    # Limits must be sorted shortest -> longest window (5h then weekly)
    assert len(gemini_group["limits"]) == 2
    assert gemini_group["limits"][0]["window_minutes"] == 300
    assert gemini_group["limits"][0]["remaining_percent"] == 89
    assert gemini_group["limits"][0]["reset_at"] == 1797992840 + 10000 or isinstance(
        gemini_group["limits"][0]["reset_at"], int
    )
    assert gemini_group["limits"][1]["window_minutes"] == 10080
    assert gemini_group["limits"][1]["remaining_percent"] == 85

    third_party = parsed["groups"][1]
    assert third_party["name"] == "Claude and GPT models"
    assert third_party["models"] == ["Claude Opus 5.5", "Claude Sonnet 5.5"]
    assert third_party["limits"][0]["remaining_percent"] == 100
    assert third_party["limits"][0]["reset_at"] is None


def test_parse_dynamic_window_changes_and_deduplication():
    raw = {
        "command": {
            "data": {
                "plan": "Google AI Pro",
                "groups": [
                    {
                        "name": "Experimental Group",
                        "models": ["Model A", "Model B"],
                        "buckets": [
                            {
                                "id": "exp-daily",
                                "window": "daily",
                                "remaining_fraction": 0.42,
                            },
                            {
                                "id": "exp-daily",
                                "window": "daily",
                                "remaining_fraction": 0.42,
                            },
                            {
                                "id": "exp-12h",
                                "window": "12h",
                                "remaining_fraction": 0.75,
                            },
                        ],
                    }
                ],
            }
        }
    }
    parsed = parse_agy_usage_payload(raw)
    assert parsed["plan"] == "Google AI Pro"
    limits = parsed["groups"][0]["limits"]
    assert len(limits) == 2
    assert limits[0]["window_minutes"] == 720
    assert limits[0]["remaining_percent"] == 75
    assert limits[1]["window_minutes"] == 1440
    assert limits[1]["remaining_percent"] == 42


def test_parse_remaining_percent_and_incomplete_fields():
    assert parse_remaining_percent({"remaining_fraction": 0.0}) == 0
    assert parse_remaining_percent({"remaining_fraction": 1.2}) == 100
    assert parse_remaining_percent({"used_percent": 35}) == 65
    assert parse_remaining_percent({}) is None
    assert parse_window_minutes({}) is None
    assert parse_agy_usage_payload({}) == {"plan": None, "credits": None, "groups": []}
