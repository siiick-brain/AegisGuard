import json
from pathlib import Path

import pytest

from tools.cheatsim.live import Plan, run_session
from tools.evaluate_sim import join, parse_detections, seeds, summarize


def label(player: int, cheat: str, injected: int | None) -> dict[str, object]:
    return {"cohort": "c", "player_id": player, "run_id": f"r{player}", "cheat": cheat,
            "preset": "obvious" if cheat != "off" else "off", "first_injection_ms": injected}


def line(player: int, at: int, recommended: str, rule: str = "speed_exceeded") -> str:
    return json.dumps({"timestamp_ms": at, "level": "warning", "event": "rule_detection",
                       "message": f"rule={rule} player={player} tick=10 recommended={recommended} applied=observe"})


def test_join_reports_hit_miss_late_and_unlabelled_false_positive() -> None:
    labels = [label(7, "speed", 1000), label(8, "teleport", 1000), label(9, "aim_snap", 1000), label(10, "off", None)]
    log = [
        line(7, 900, "review"),          # before injection, ignored for the cheat run
        line(7, 2500, "observe"),
        line(7, 3000, "review"),         # hit after 2000 ms
        line(9, 7500, "throttle"),       # late: 6500 ms
        line(10, 4000, "review"),        # legitimate run flagged
        line(11, 4000, "review"),        # no label at all
        "not json",
        json.dumps({"event": "http_response", "message": "200 OK"}),
    ]
    scored = join(labels, parse_detections(log, "c"))
    runs = {run["player_id"]: run for run in scored["runs"]}
    assert runs[7]["detected"] and runs[7]["time_to_detect_ms"] == 2000 and runs[7]["within_window"]
    assert runs[7]["time_to_detect_ticks"] == 120
    assert runs[8]["detected"] is False and runs[8]["time_to_detect_ms"] is None
    assert runs[9]["detected"] and not runs[9]["within_window"] and runs[9]["highest_level"] == 2
    assert runs[10]["false_positive"] is True
    assert [d["player_id"] for d in scored["unlabelled"]] == [11]
    summary = summarize(scored)
    assert summary["unlabelled"] == 1 and summary["single_signal_kicks"] == 0


def test_single_rule_kick_is_counted_for_t4() -> None:
    scored = join([label(7, "speed", 0)], parse_detections([line(7, 10, "disconnect")], "c"))
    assert summarize(scored)["single_signal_kicks"] == 1


def test_evaluation_uses_the_frozen_evaluation_seeds() -> None:
    assert seeds() == [10427, 12007, 13217, 14519, 15901, 17317, 18917, 20353, 22003, 23609]


@pytest.mark.parametrize("host", ["8.8.8.8", "10.0.0.5", "0.0.0.0", "172.32.0.1"])
def test_live_session_refuses_non_loopback_hosts(tmp_path: Path, host: str) -> None:
    token = tmp_path / "t"
    token.write_text("00" * 32, encoding="ascii")
    with pytest.raises(ValueError):
        run_session(Plan("r", 1, 7, token), host, 1, tmp_path / "ca.pem")


def test_plan_rejects_unknown_cheat(tmp_path: Path) -> None:
    with pytest.raises(ValueError):
        Plan("r", 1, 7, tmp_path / "t", cheat="fly", preset="obvious")
