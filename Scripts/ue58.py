"""Check the editor before import and export MoonCourt after graph validation."""

import argparse
import json
from pathlib import Path
import re
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
PACKAGES = {".uasset", ".umap"}
REQUIRED = {"MoonCourt.umap", "M_Glow.uasset", "ABP_Hero.uasset", "ABP_Zombie.uasset"}


def check_engine(directory):
    source = directory / "Engine/Build/Build.version"
    version = json.loads(source.read_text(encoding="utf-8-sig"))
    detected = (version.get("MajorVersion"), version.get("MinorVersion"))
    if detected != (5, 8):
        raise ValueError(f"В UE_ROOT найден UE {detected[0]}.{detected[1]}. Для этой ветки нужен UE 5.8.")


def packages(content):
    for path in sorted(content.rglob("*")):
        if path.name.startswith("._") or not path.is_file() or path.suffix not in PACKAGES:
            continue
        with path.open("rb") as stream:
            header = stream.read(4096)
        if not header.startswith(bytes.fromhex("c1832a9e")):
            raise ValueError(f"Повреждён пакет {path}. Проверьте копию проекта.")
        # Installed builds serialize the release branch in the package summary.
        # Custom engine builds may omit it. The editor must still load each asset.
        release = re.search(rb"\+\+UE5\+Release-(\d+)\.(\d+)", header)
        if release and tuple(map(int, release.groups())) > (5, 8):
            raise ValueError(f"{path.name} сохранён в более новой версии UE. "
                             "Распакуйте ветку ue5.8 в отдельную папку, без Content/Mage из 5.9.")
        yield path


def export_assets(root):
    content = root / "Content/Mage"
    files = list(packages(content))
    missing = REQUIRED - {p.name for p in files if p.parent == content}
    for role in ("Hero", "Zombie"):
        if not any((content / role) in p.parents and p.suffix == ".uasset" for p in files):
            missing.add(role)
    if missing:
        raise ValueError("В Content/Mage отсутствуют " + ", ".join(sorted(missing)))
    output = root / "Saved/Mage-UE58.zip"
    output.parent.mkdir(exist_ok=True)
    # Keep the last complete export if compression or the CRC check fails.
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        staged = Path(tmp) / output.name
        with zipfile.ZipFile(staged, "w", zipfile.ZIP_DEFLATED) as archive:
            for package in files:
                archive.write(package, package.relative_to(root))
                for suffix in (".ubulk", ".uexp", ".uptnl"):
                    sidecar = package.with_suffix(suffix)
                    if sidecar.is_file():
                        archive.write(sidecar, sidecar.relative_to(root))
        with zipfile.ZipFile(staged) as archive:
            if archive.testzip() is not None:
                raise ValueError("Архив не прошёл проверку CRC.")
        staged.replace(output)
    print(f"Архив UE 5.8 ({len(files)} пакетов) — {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check-engine", type=Path)
    mode.add_argument("--archive", action="store_true")
    args = parser.parse_args()
    try:
        if args.check_engine:
            check_engine(args.check_engine)
            list(packages(ROOT / "Content/Mage"))
        else:
            export_assets(ROOT)
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        raise SystemExit(f"MoonCourt — {exc}") from exc
