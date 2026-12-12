# -*- coding: utf-8 -*-
# SPROUT floor: visual check. Top-down ortho captures of a temporary plane (Entry map, nothing saved).
# 見た目確認用。一時的な床を真上から撮影する（何も保存しない）。
import unreal, time, json
OUT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()) + "SproutFloorCaptures"   # output folder / 出力先
mel = unreal.MaterialEditingLibrary
ell = unreal.EditorLevelLibrary
world = ell.get_editor_world()
def log(*a): unreal.log_warning("[SPROUT_CAP] " + " ".join(str(x) for x in a))
plane_mesh = unreal.load_asset("/Engine/BasicShapes/Plane")
src_mi = unreal.load_asset("/Game/Artwork/Tex/Bitworld3_Mat_Inst")
new_mi = unreal.load_asset("/Game/Sprout/Materials/MI_SproutRainbowFloor")
spawned = []
def spawn(cls, loc, rot=unreal.Rotator(0, 0, 0)):
    a = ell.spawn_actor_from_class(cls, loc, rot); spawned.append(a); return a
# same transform as Plane8 so world coords match / Plane8 と同じ配置
floor = spawn(unreal.StaticMeshActor, unreal.Vector(290, -160, 290), unreal.Rotator(0, 0, 37))
floor.set_actor_scale3d(unreal.Vector(9, 9, 1))
smc = floor.static_mesh_component
smc.set_static_mesh(plane_mesh)
light = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 1000), unreal.Rotator(0, -90, 0))  # roll, pitch, yaw order differs; set below
light.set_actor_rotation(unreal.Rotator(roll=0, pitch=-90, yaw=0), False)
cap_actor = spawn(unreal.SceneCapture2D, unreal.Vector(290, -160, 1290))
cap_actor.set_actor_rotation(unreal.Rotator(roll=0, pitch=-90, yaw=37 + 90), False)
cap = cap_actor.capture_component2d
cap.set_editor_property("projection_type", unreal.CameraProjectionMode.ORTHOGRAPHIC)
cap.set_editor_property("ortho_width", 900.0)
cap.set_editor_property("capture_every_frame", False)
cap.set_editor_property("capture_on_movement", False)
rt = unreal.RenderingLibrary.create_render_target2d(world, 1024, 1024, unreal.TextureRenderTargetFormat.RTF_RGBA8)
cap.set_editor_property("texture_target", rt)
mid = smc.create_dynamic_material_instance(0, new_mi)

SHOTS = [("warm_src", src_mi, unreal.SceneCaptureSource.SCS_BASE_COLOR, {}),
         ("warm_new", new_mi, unreal.SceneCaptureSource.SCS_BASE_COLOR, {}),
         ("src_final", src_mi, unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR, {}),
         ("new_final", new_mi, unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR, {}),
         ("src_base", src_mi, unreal.SceneCaptureSource.SCS_BASE_COLOR, {}),
         ("new_base", new_mi, unreal.SceneCaptureSource.SCS_BASE_COLOR, {}),
         ("rev150", mid, unreal.SceneCaptureSource.SCS_BASE_COLOR, {"RevealDistanceCm": 150.0}),
         ("rev400", mid, unreal.SceneCaptureSource.SCS_BASE_COLOR, {"RevealDistanceCm": 400.0}),
         ("rev700_glow_wave", mid, unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR,
          {"RevealDistanceCm": 700.0, "FrontGlowStrength": 4.0, "Wave0": unreal.LinearColor(0, 0.6, 1.0, 0)})]
S = {"i": 0, "t": time.time(), "phase": 0}
def apply_and_capture(name, m, src, params):
    smc.set_material(0, m)
    for k, v in params.items():
        if isinstance(v, unreal.LinearColor):
            m.set_vector_parameter_value(k, v)
        else:
            m.set_scalar_parameter_value(k, v)
    cap.set_editor_property("capture_source", src)
    cap.capture_scene()
def tick(dt):
    try:
        tick2(dt)
    except Exception as e:
        log("ERROR", repr(e)); S["i"] = 99
        unreal.unregister_slate_post_tick_callback(H)
        unreal.SystemLibrary.quit_editor()
def tick2(dt):
    if time.time() - S["t"] < (20.0 if S["i"] == 0 else 6.0):   # let shaders/textures finish / シェーダー待ち
        return
    i = S["i"]
    if i < len(SHOTS):
        if S["phase"] == 0:
            n, m, src, p = SHOTS[i]
            apply_and_capture(n, m, src, p); S["phase"] = 1
        elif S["phase"] < 4:
            S["phase"] += 1
            if S["phase"] == 3:
                n = SHOTS[i][0]
                n0, m, src, p = SHOTS[i]
                apply_and_capture(n0, m, src, p)   # capture again after a few frames (streaming)
        else:
            n = SHOTS[i][0]
            unreal.RenderingLibrary.export_render_target(world, rt, OUT, n + ".png")
            log("exported", n)
            S["i"] += 1; S["phase"] = 0; S["t"] = time.time() - 5.0
        return
    for a in spawned:
        ell.destroy_actor(a)
    try:
        world.get_outermost().set_dirty_flag(False)
    except Exception as e:
        log("dirty flag", e)
    unreal.unregister_slate_post_tick_callback(H)
    unreal.SystemLibrary.quit_editor()
H = unreal.register_slate_post_tick_callback(tick)
log("registered")
