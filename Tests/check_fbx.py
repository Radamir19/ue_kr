"""Check supplied FBX assets in Blender without touching the Unreal project.

Run from the root with blender -b --factory-startup --python-exit-code 1 -P Tests/check_fbx.py
"""
import statistics
from pathlib import Path

import bpy
from mathutils import Vector


ART = Path(__file__).resolve().parents[1] / "Content" / "SourceArt"
# Counts include both endpoints. All frame indices below start at zero.
CLIPS = {
    "Hero": {"Idle": 55, "Running": 23, "RunBack": 20, "RunLeft": 24,
             "RunRight": 24, "SpellCast": 70, "Death": 107},
    "Zombie": {"Idle": 130, "Walk": 121, "Running": 25, "HitRight": 76, "FallBack": 85},
}
BONES = ("Hips", "Head", "RightHand", "LeftToeBase", "RightToeBase")


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def check_motion(name, frames):
    first, last = frames[0], frames[-1]
    if name in ("Death", "FallBack"):
        require(first["Head"].z > 120 and last["Head"].z < 25 and last["Hips"].z < 25,
                f"{name}: expected upright start and prone end")
    elif name == "SpellCast":
        wrist = frames[29]["RightHand"]
        require(wrist.x > 90 and abs(wrist.y) < 6 and 100 < wrist.z < 135,
                f"SpellCast: right hand not extended along aim at 29/69, got {wrist}")
        require(frames[14]["RightHand"].x < 0 and last["RightHand"].x < 0,
                "SpellCast: missing windup or recovery")
    elif name == "HitRight":
        hands = [p["RightHand"] for p in frames]
        peak = max(range(len(hands)), key=lambda i: hands[i].x)
        require(peak == 32 and hands[peak].x > 100 and abs(hands[peak].y) < 10
                and hands[30].y > 40 and hands[34].y < -30,
                f"HitRight: unexpected hand sweep at {peak}/75")
    else:
        require((last["Hips"] - first["Hips"]).length < 3,
                f"{name}: pelvis drifts between loop endpoints")
        if name == "Idle":
            require(max((p["Hips"] - first["Hips"]).length for p in frames) < 12,
                    "Idle: pelvis travels too far")
        else:
            # The planted toe moves opposite the intended direction in an in-place clip.
            axis = 1 if name in ("RunLeft", "RunRight") else 0
            sign = -1 if name in ("RunLeft", "RunBack") else 1
            speeds = []
            for a, b in zip(frames, frames[1:]):
                toe = min(("LeftToeBase", "RightToeBase"), key=lambda k: a[k].z)
                speeds.append(30 * sign * (a[toe][axis] - b[toe][axis]))
            speed = statistics.median(speeds)
            require(speed > (15 if name == "Walk" else 150),
                    f"{name}: wrong direction or insufficient movement: {speed:.1f} cm/s")


def check_asset(model, clips):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    result = bpy.ops.import_scene.fbx(filepath=str(ART / (model + ".fbx")), use_anim=True)
    require("FINISHED" in result, f"Could not import {model}")
    scene = bpy.context.scene
    require(scene.render.fps / scene.render.fps_base == 30, f"{model}: expected 30 fps")
    rig = bpy.data.objects[model]
    require(rig.type == "ARMATURE", f"{model}: missing armature")
    meshes = [m for m in scene.objects if m.type == "MESH" and m.find_armature() == rig]
    require(len(meshes) == 1 and meshes[0].vertex_groups and meshes[0].data.polygons,
            f"{model}: missing skinned geometry")
    for kind in ("diffuse", "normal"):
        require(any(kind in img.name.lower() and img.packed_file for img in bpy.data.images),
                f"{model}: missing embedded {kind} texture")

    joints = {k: rig.pose.bones["mixamorig:" + k] for k in BONES}
    # Blender coordinates in metres → character-local forward/right/up in cm.
    # The hero FBX is ten times larger than intended.
    scale = 10 if model == "Hero" else 100
    actions = {a.name.rsplit("|", 1)[-1]: a for a in bpy.data.actions}
    for name, count in clips.items():
        require(name in actions, f"{model}: missing animation {name}")
        action = actions[name]
        start, end = map(int, action.frame_range)
        require(end - start + 1 == count, f"{model}/{name}: changed sample count")
        rig.animation_data.action = action
        frames = []
        for frame in range(start, end + 1):
            scene.frame_set(frame)
            require(rig.matrix_world.translation.length * scale < 0.1, f"{name}: root drift")
            pose = {}
            for key, joint in joints.items():
                x, y, z = rig.matrix_world @ joint.head
                pose[key] = Vector((-y, -x, z)) * scale
            frames.append(pose)
        check_motion(name, frames)
        print(f"PASS {model}/{name}: {count} samples, {(count - 1) / 30:.3f} s")


if __name__ == "__main__":
    require(bpy.app.background, "Run in background (-b) to avoid replacing an open scene")
    for asset, required in CLIPS.items():
        check_asset(asset, required)
    print(f"FBX verification passed: {sum(map(len, CLIPS.values()))} clips")
