"""Automation can exit with status zero on skipped, missing or failed tests."""
import json
from pathlib import Path
import sys

report = Path(sys.argv[1])
if not report.is_file():
    sys.exit(f"Нет свежего отчёта {report}")
result = json.loads(report.read_text(encoding="utf-8-sig"))
name = "MageSurvival.Integration.MoonCourt"
tests = result.get("tests", [])
if not any(t.get("fullTestPath") == name for t in tests):
    sys.exit(f"В отчёте отсутствует {name}")
if (any(t.get("state") != "Success" for t in tests)
        or any(result.get(key, 0) for key in ("failed", "notRun", "inProcess"))):
    sys.exit(f"Проверка не пройдена. Подробности в {report}")
print(f"PASS {name}")
