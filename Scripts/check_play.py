"""Check the real -game startup independently of the in-editor Play test."""

from pathlib import Path
import re
import sys


def check_play(log):
    ready = set()
    for line in log:
        if "LogMoonRig: Error:" in line or re.search(r"Missing (Hero|Zombie) mesh or Animation Blueprint", line):
            raise ValueError(line.strip())
        match = re.search(r"LogMoonRig: (?:Display: )?Ready (Hero|Zombie) mesh=", line)
        if match:
            ready.add(match.group(1))
    missing = {"Hero", "Zombie"} - ready
    if missing:
        raise ValueError("Нет подтверждения загрузки " + ", ".join(sorted(missing)))


if __name__ == "__main__":
    path = Path(sys.argv[1])
    try:
        with path.open(encoding="utf-8-sig", errors="replace") as stream:
            check_play(stream)
    except (OSError, ValueError) as error:
        raise SystemExit(f"{error}\nЛог игры — {path}") from error
    print("PASS MoonCourt — модели и анимации Hero и Zombie загружены")
