#!/bin/bash
set -euo pipefail

root="$(cd -- "$(dirname -- "$0")" && pwd)"
cd "$root"
mode="${1:---open}"
case "$mode" in
    --open|--play|--prepare|--test) ;;
    *) echo "bash Launch.command [--open|--play|--prepare|--test]" >&2; exit 2 ;;
esac
project="$root/MageSurvival.uproject"
platform="$(uname -s)"
if [[ -z "${UE_ROOT:-}" ]]; then
    for home in "/Users/Shared/Epic Games/UE_5.8" "$HOME/Unreal/UE_5.8" "$HOME/Epic Games/UE_5.8" "/opt/UE_5.8"; do
        if [[ -d "$home/Engine" ]]; then UE_ROOT="$home"; break; fi
    done
fi
if [[ -z "${UE_ROOT:-}" || ! -d "$UE_ROOT/Engine" ]]; then
    echo 'Нужен Unreal Engine 5.8. Укажите каталог с папкой Engine.' >&2
    echo 'UE_ROOT="/Users/Shared/Epic Games/UE_5.8" bash Launch.command' >&2
    exit 1
fi
python3 Scripts/ue58.py --check-engine "$UE_ROOT"
case "$platform" in
    Darwin) platform=Mac; editor="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" ;;
    Linux) editor="$UE_ROOT/Engine/Binaries/Linux/UnrealEditor" ;;
    *) echo "Поддерживается macOS или Linux." >&2; exit 1 ;;
esac
build="$UE_ROOT/Engine/Build/BatchFiles/$platform/Build.sh"
if [[ ! -x "$editor" || ! -f "$build" ]]; then
    echo "Проверьте установку Unreal Editor и Build.sh в $UE_ROOT" >&2
    exit 1
fi
mkdir -p Saved/Logs
echo "Сборка MageSurvivalEditor ($platform)"
bash "$build" MageSurvivalEditor "$platform" Development "$project" -WaitMutex -NoHotReloadFromIDE
cd "$root"
common=(-unattended -NoSound -nosplash -nop4 -stdout -FullStdOutLogOutput)
marker="$root/Saved/MageImport.ok"
ready="$root/Saved/MageGraphs.ok"
# A fresh checkout contains the packages but no local Saved/ markers.
# An empty marker means a previous preparation stopped before validation.
if [[ "$mode" == --prepare || "$mode" == --test || ( -e "$ready" && ! -s "$ready" ) ||
      ! -s Content/Mage/MoonCourt.umap || ! -s Content/Mage/M_Glow.uasset ||
      ! -s Content/Mage/ABP_Hero.uasset || ! -s Content/Mage/ABP_Zombie.uasset ||
      ! -s Content/Mage/Hero/Hero.uasset || ! -s Content/Mage/Zombie/Zombie.uasset ]]; then
    echo "Подготовка моделей, проверка анимаций и карты"
    # Use the built-in map before MoonCourt exists. A valid marker must come from this run.
    : > "$marker"
    : > "$ready"
    "$editor" "$project" /Engine/Maps/Entry "${common[@]}" \
        '-ini:Engine:[ConsoleVariables]:Interchange.FeatureFlags.Import.FBX=False' \
        "-ExecutePythonScript=$root/Scripts/prepare.py" "-abslog=$root/Saved/Logs/Import.log"
    if [[ ! -s "$marker" || ! -f Content/Mage/MoonCourt.umap || ! -f Content/Mage/M_Glow.uasset ]]; then
        echo 'Импорт не завершён. Откройте Saved/Logs/Import.log.' >&2
        exit 1
    fi
    echo "Компиляция и проверка Animation Blueprint"
    "$editor" "$project" -run=MakeMageAnim "${common[@]}" -nullrhi "-abslog=$root/Saved/Logs/Graphs.log"
    for name in Hero Zombie; do
        if [[ ! -s "Content/Mage/ABP_$name.uasset" ]]; then
            echo "Отсутствует ABP_$name. Откройте Saved/Logs/Graphs.log." >&2
            exit 1
        fi
    done
    "$editor" "$project" -run=MakeMageAnim -ValidateOnly "${common[@]}" -nullrhi "-abslog=$root/Saved/Logs/Validate.log"
    python3 Scripts/ue58.py --archive
    echo OK > "$ready"
fi

case "$mode" in
    --prepare) echo "Контент подготовлен." ;;
    --play)
        "$editor" "$project" /Game/Mage/MoonCourt -game -windowed -ResX=1280 -ResY=720 \
            "-abslog=$root/Saved/Logs/Play.log"
        python3 Scripts/check_play.py "$root/Saved/Logs/Play.log"
        ;;
    --test)
        mkdir -p Saved/Automation
        report="$(mktemp -d "$root/Saved/Automation/MoonCourt.XXXXXX")"
        echo "Отчёт: $report"
        "$editor" "$project" /Game/Mage/MoonCourt "${common[@]}" -nullrhi \
            '-ExecCmds=Automation RunTests MageSurvival.Integration.MoonCourt' \
            '-TestExit=Automation Test Queue Empty' "-ReportExportPath=$report"
        python3 Scripts/check_report.py "$report/index.json"
        ;;
    --open) exec "$editor" "$project" /Game/Mage/MoonCourt ;;
esac
