"""Generate MoonCourt from the editor menu, editor startup or Launch.command."""

from pathlib import Path

import unreal


ROOT = "/Game/Mage"
LEVEL = ROOT + "/MoonCourt"
GLOW = ROOT + "/M_Glow"
ASSETS = unreal.EditorAssetLibrary
MATERIALS = unreal.MaterialEditingLibrary

# Number of frame intervals at 30 Hz, measured in the supplied FBX files.
# Attack and death timings in the game rely on the entire take being imported.
CLIPS = {
    "Hero": {"Idle": 54, "Running": 22, "RunBack": 19, "RunLeft": 23,
             "RunRight": 23, "SpellCast": 69, "Death": 106},
    "Zombie": {"Idle": 129, "Walk": 120, "Running": 24, "HitRight": 75, "FallBack": 84},
}


def require(condition, message):
    if not condition:
        raise RuntimeError(f"Mage import: {message}")


def package_file(project, name, suffix=".uasset"):
    return project / "Content" / (name.removeprefix("/Game/") + suffix)


def find_take(names, take):
    """Match the same name forms as MakeMageAnim, including FBX stack prefixes."""
    wanted = take.lower()
    matches = []
    for name in names:
        key = name.lower()
        if not key.endswith(wanted) or (wanted == "idle" and key.endswith("longidle")):
            continue
        prefix = key[:-len(wanted)]
        score = 3 if not prefix else (1 if prefix[-1].isalnum() else 2)
        matches.append((score, name))

    require(matches, f"missing {take}, found {sorted(names)}")
    matches.sort(reverse=True)
    require(len(matches) == 1 or matches[0][0] != matches[1][0],
            f"ambiguous {take}: {matches}")
    return matches[0][1]


def import_fbx(source, directory):
    task = unreal.AssetImportTask()
    task.filename = str(source)
    task.destination_path = directory
    task.automated = True
    task.replace_existing = False
    task.save = True

    # Legacy FBX exposes take import settings via FbxImportUI. On builds with
    # Interchange enabled let the project FBX pipeline detect the skinned mesh.
    legacy = (hasattr(unreal, "FbxFactory") and hasattr(unreal, "FbxImportUI")
              and not unreal.SystemLibrary.get_console_variable_bool_value(
                  "Interchange.FeatureFlags.Import.FBX"))
    if legacy:
        options = unreal.FbxImportUI()
        skeletal = unreal.FBXImportType.FBXIT_SKELETAL_MESH
        options.set_editor_property("automated_import_should_detect_type", False)
        options.set_editor_property("original_import_type", skeletal)
        options.set_editor_property("mesh_type_to_import", skeletal)
        options.set_editor_property("import_as_skeletal", True)
        options.set_editor_property("import_mesh", True)
        options.set_editor_property("import_animations", True)
        options.set_editor_property("import_materials", True)
        options.set_editor_property("import_textures", True)
        options.set_editor_property("create_physics_asset", False)
        anim = options.get_editor_property("anim_sequence_import_data")
        anim.set_editor_property("animation_length", unreal.FBXAnimationLengthImportType.FBXALIT_EXPORTED_TIME)
        anim.set_editor_property("import_bone_tracks", True)
        anim.set_editor_property("use_default_sample_rate", True)
        task.options = options
        task.factory = unreal.FbxFactory()

    unreal.log(f"Importing {source.name} via {'FBX factory' if legacy else 'Interchange'}")
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    task.get_objects()  # Wait for deferred importers before querying the registry.


def load_cast(project, name):
    directory = ROOT + "/" + name
    on_disk = package_file(project, directory, "")
    existing = on_disk.is_dir() and any(on_disk.rglob("*.uasset"))
    if not existing:
        source = project / "Content" / "SourceArt" / f"{name}.fbx"
        require(source.is_file(), f"missing {source}")
        import_fbx(source, directory)

    # Check the whole directory: the legacy task may only report the mesh in
    # imported_object_paths, and Interchange can put the clips in subfolders.
    paths = ASSETS.list_assets(directory, recursive=True)
    objects = [ASSETS.load_asset(p) for p in paths]
    meshes = [a for a in objects if isinstance(a, unreal.SkeletalMesh)]
    require(len(meshes) == 1, f"{directory}: expected one skeletal mesh, found {len(meshes)}")
    # Standalone startup loads this object before registry discovery finishes.
    expected = f"{directory}/{name}.{name}"
    require(meshes[0].get_path_name() == expected,
            f"expected character mesh {expected}, found {meshes[0].get_path_name()}")
    skeleton = meshes[0].get_editor_property("skeleton")
    require(skeleton is not None, f"{name}: missing skeleton")
    slots = meshes[0].get_editor_property("materials")
    require(any(slot.material_interface for slot in slots), f"{name}: missing material")
    textures = [a for a in objects if isinstance(a, unreal.Texture2D)]
    require(textures, f"{name}: no embedded texture imported")
    sequences = [a for a in objects if isinstance(a, unreal.AnimSequence)]
    clips = {a.get_name(): a for a in sequences}
    require(len(clips) == len(sequences), f"{directory}: duplicate animation names")
    for take, frames in CLIPS[name].items():
        clip = clips[find_take(clips, take)]
        require(clip.get_editor_property("skeleton") == skeleton,
                f"{clip.get_name()}: wrong skeleton")
        seconds = clip.get_play_length()
        require(abs(seconds * 30 - frames) <= 1.01,
                f"{clip.get_name()}: expected {frames}/30 s, got {seconds:.3f} s")
        unreal.log(f"{name}/{take}: {clip.get_name()} ({seconds:.3f} s)")

    for sequence in sequences:
        for option in ("enable_root_motion", "force_root_lock"):
            if sequence.get_editor_property(option):
                require(not existing, f"{sequence.get_name()}: disable {option} on existing clip")
                sequence.set_editor_property(option, False)
                require(ASSETS.save_loaded_asset(sequence, False),
                        f"could not save {sequence.get_name()}")
    # Some FBX factories save the mesh via task.save but leave secondary
    # packages in memory. Persist missing files only for this fresh import.
    for obj in objects:
        require(obj is not None, f"{directory}: asset failed to load")
        path = package_file(project, obj.get_path_name().split(".")[0])
        if not existing and not path.is_file():
            require(ASSETS.save_loaded_asset(obj, False), f"could not save {path}")
        require(path.is_file(), f"asset was not saved: {path}")
    unreal.log(f"{name}: {len(sequences)} animations, {len(textures)} textures")


def make_glow(project):
    path = package_file(project, GLOW)
    if path.exists() or ASSETS.does_asset_exist(GLOW):
        material = ASSETS.load_asset(GLOW)
    else:
        material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_Glow", ROOT, unreal.Material, unreal.MaterialFactoryNew())
        require(material, f"could not create {GLOW}")
        material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        color = MATERIALS.create_material_expression(
            material, unreal.MaterialExpressionVectorParameter, -380, 0)
        require(color, "could not create vector parameter")
        color.set_editor_property("parameter_name", "Glow")
        color.set_editor_property("default_value", unreal.LinearColor(4.0, 0.6, 0.1, 1.0))
        require(MATERIALS.connect_material_property(color, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR),
                "could not connect Glow to Emissive Color")
        usage = getattr(unreal.MaterialUsage, "MATUSAGE_INSTANCED_STATIC_MESHES", None)
        if usage is not None:
            MATERIALS.set_material_usage(material, usage)
        else:
            material.set_editor_property("used_with_instanced_static_meshes", True)
        MATERIALS.recompile_material(material)
        require(ASSETS.save_loaded_asset(material, False), f"could not save {GLOW}")

    require(isinstance(material, unreal.Material) and path.is_file(), f"missing {GLOW}")
    require(material.get_editor_property("shading_model") == unreal.MaterialShadingModel.MSM_UNLIT,
            f"{GLOW} must be Unlit")
    require(material.get_editor_property("used_with_instanced_static_meshes"),
            f"{GLOW} must support instanced static meshes")
    require("Glow" in map(str, MATERIALS.get_vector_parameter_names(material)),
            f"missing Glow parameter on {GLOW}")


def prepare():
    version = unreal.SystemLibrary.get_engine_version()
    require(version.startswith("5.8."), f"Open the ue5.8 branch in Unreal Engine 5.8 (running {version})")
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    marker = project / "Saved" / "MageImport.ok"
    marker.parent.mkdir(parents=True, exist_ok=True)
    marker.unlink(missing_ok=True)
    unreal.AssetRegistryHelpers.get_asset_registry().wait_for_completion()
    if not ASSETS.does_directory_exist(ROOT):
        require(ASSETS.make_directory(ROOT), f"could not create {ROOT}")
    for name in CLIPS:
        load_cast(project, name)
    make_glow(project)

    # new_level saves the blank map. Loading an existing map never edits it.
    editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    level_path = package_file(project, LEVEL, ".umap")
    if level_path.exists():
        require(editor.load_level(LEVEL), f"could not load existing map {LEVEL}")
    else:
        require(editor.new_level(LEVEL), f"could not create {LEVEL}")
    require(level_path.is_file(), f"missing map {level_path}")
    unreal.log("Mage import OK: Hero, Zombie, M_Glow and MoonCourt")
    marker.write_text("OK\n", encoding="utf-8")


def prepare_in_editor():
    if unreal.EditorLoadingAndSavingUtils.get_dirty_map_packages():
        raise RuntimeError("Save your map changes before preparing MoonCourt.")
    prepare()
    require(unreal.MageAssetLibrary.build_mage_graphs(False),
            "could not build Animation Blueprints, see LogMageGraph")
    project = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    for role in CLIPS:
        path = package_file(project, ROOT + "/ABP_" + role)
        require(path.is_file(), f"missing {path}")
    unreal.log("MoonCourt: ready for Play")


if __name__ == "__main__":
    if "-unattended" in unreal.SystemLibrary.get_command_line().lower():
        # Launch.command builds and reopens the graphs in separate processes.
        prepare()
    else:
        prepare_in_editor()
