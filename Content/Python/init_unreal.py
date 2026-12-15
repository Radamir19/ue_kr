"""Prepare MoonCourt on interactive editor startup from a clean checkout."""

from pathlib import Path
import runpy
import traceback

import unreal


def _open_moon_court():
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    folder = project / "Content" / "Mage"
    required = ("MoonCourt.umap", "M_Glow.uasset", "ABP_Hero.uasset", "ABP_Zombie.uasset")
    if (all((folder / name).is_file() for name in required)
            and all(any((folder / role).rglob("*.uasset")) for role in ("Hero", "Zombie"))):
        editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        if not editor.load_level("/Game/Mage/MoonCourt"):
            raise RuntimeError("Cannot load /Game/Mage/MoonCourt")
        return

    unreal.log("MoonCourt: preparing character assets, material, map and Animation Blueprints")
    importer = runpy.run_path(str(project / "Scripts" / "prepare.py"))
    importer["prepare_in_editor"]()


def _schedule_moon_court():
    # Launch.command, commandlets and automated tests manage their own startup.
    args = unreal.SystemLibrary.get_command_line().lower()
    if any(flag in args for flag in ("-run=", "-unattended", "-executepythonscript=", "-game")):
        return

    def on_tick(_delta):
        if unreal.AssetRegistryHelpers.get_asset_registry().is_loading_assets():
            return
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        if not world:
            return
        # Loading a level can pump the editor loop. Unsubscribe before importing.
        unreal.unregister_slate_post_tick_callback(handle)
        try:
            if world.get_path_name().split(".")[0] != "/Engine/Maps/Entry":
                return
            if unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages():
                unreal.log_warning("MoonCourt: skipping setup because a map has unsaved changes")
                return
            _open_moon_court()
        except Exception:
            unreal.log_error("MoonCourt setup failed.\n" + traceback.format_exc())
            unreal.EditorDialog.show_message(
                "MoonCourt", "Asset setup failed. See the Output Log and Saved/Logs/MageSurvival.log.",
                unreal.AppMsgType.OK)

    handle = unreal.register_slate_post_tick_callback(on_tick)


_schedule_moon_court()
