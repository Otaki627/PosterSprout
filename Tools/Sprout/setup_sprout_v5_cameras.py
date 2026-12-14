"""SPROUT v5 camera work (2026-12-13): one Level Sequence per camera mode (00-10) and per combined sequence (A-D).

日本語:
  カメラワークを比べるためのシーケンスを /Game/Sprout/V5/Camera に作ります（作り直すと上書き）。
    LS_Sprout_v5_Cam00_Original 〜 LS_Sprout_v5_Cam10_VerticalWave   カメラワーク 1 つずつ
    LS_Sprout_v5_SeqA_Cinematic 〜 LS_Sprout_v5_SeqD_Dynamic          複合シーケンス
    LS_Sprout_v5_Arc_A_SoftOrganic_Steady 〜 LS_Sprout_v5_Arc_D_Playful_Varied
                                      13 Arc Pass-Through のプリセット A〜D × 地球の進み方（Steady = 緩急なし、
                                      Varied = 緩急あり）。2026-12-13 追加。緩急ありの落ち方は FeatherFlutter、
                                      緩急なしは降る物なし（白へ切り替わる 1 つだけ）
                                      （前の LS_Sprout_v5_Arc_A_SoftOrganic など 4 本は、作り直す時に消します）
    LS_Sprout_v5_Fall_FeatherFlutter_Cam00                            今のカメラのまま、落ち方だけ FeatherFlutter
    LS_Sprout_v5_Ref_Organic / _Ref_Soft / _Ref_Dynamic               14 Reference Flight（参考映像のカメラの動き。傾きながら
                                      振り返り、弧を描いて追い、浮かんで落ち着いてから今のカメラへつなぐ）。
                                      地球は緩急なし、降る物なし。2026-12-13 追加
    LS_Sprout_v5_Fly_C_Rhythmic / _Fly_A_Dynamic / _Fly_B_Organic    15 Flythrough（疾走感：振り返ってから低く一気に駆け抜け、
                                      ゆっくり落ち着いて今のカメラへつなぐ）。地球は緩急なし、落ち方は FeatherFlutter。2026-12-13 追加
    MRQ_Sprout_v5_CamDraft                                            確認用 JPG 540x960（0〜711 コマ）
  元の LS_Sprout_v5・L_Sprout_v5・書き出し設定には一切さわりません（レベルは読むだけで保存しません）。
  Details パネルで「SPROUT v5|9. カメラワーク」の値を変えたら、このスクリプトをもう一度動かすとシーケンスに入ります。

Run headless with the editor closed (after setup_sprout_v5.py has built the level):
  UnrealEditor-Cmd.exe "<project>\\PosterSprout.uproject" -run=pythonscript -script="<this file>" -unattended -nullrhi
Environment: SPROUT_CAM_ONLY="0,4,21" makes only those (camera mode numbers; 20-23 = sequences A-D, 30-33 = Arc A-D,
40-42 = Reference Soft / Dynamic / Organic, 50-52 = Flythrough A / B / C;
a name such as Fall_FeatherFlutter_Cam00 works too).
"""
import math
import os
import unreal

LEVEL = "/Game/Sprout/V5/L_Sprout_v5"
FOLDER = "/Game/Sprout/V5/Camera"
SRC_MRQ = "/Game/Sprout/V5/MRQ_Sprout_v5_Draft"
FPS = 30
SECONDS = 30
FRAMES = FPS * SECONDS
DRAFT_END = 711                      # the main level is used up to here (then the ending level), as the draft videos
OUT_DIR = os.path.expanduser("~/Desktop/Poster/Video/SPROUT/v5/Camera/_render").replace("\\", "/")
EXPOSURE_LIFT = 0.35                 # as setup_sprout_v5.py

# (camera number, name, fall: -1 = not keyed (the original fall), 1 = FeatherFlutter, 2 = no rain (the user, 2026-12-13:
#  "降ってくるやつ一回いらない" for the steady ones; the one falling into the white stays),
#  Earth pace with the Arc camera: -1 = not keyed, 0 = steady, 1 = varied)
PRESETS = [
    (0, "Cam00_Original", -1, -1), (1, "Cam01_RearFollow", -1, -1), (2, "Cam02_SideTracking", -1, -1),
    (3, "Cam03_FixedObservation", -1, -1), (4, "Cam04_Orbit", -1, -1), (5, "Cam05_WorldReveal", -1, -1),
    (6, "Cam06_ForegroundFlythrough", -1, -1), (7, "Cam07_FrontApproach", -1, -1), (8, "Cam08_DelayedFollow", -1, -1),
    (9, "Cam09_TrailFocus", -1, -1), (10, "Cam10_VerticalWave", -1, -1),
    (20, "SeqA_Cinematic", -1, -1), (21, "SeqB_Graphic", -1, -1), (22, "SeqC_Organic", -1, -1), (23, "SeqD_Dynamic", -1, -1),
    (30, "Arc_A_SoftOrganic_Steady", 2, 0), (31, "Arc_B_Rhythmic_Steady", 2, 0),
    (32, "Arc_C_Dreamy_Steady", 2, 0), (33, "Arc_D_Playful_Steady", 2, 0),
    (30, "Arc_A_SoftOrganic_Varied", 1, 1), (31, "Arc_B_Rhythmic_Varied", 1, 1),
    (32, "Arc_C_Dreamy_Varied", 1, 1), (33, "Arc_D_Playful_Varied", 1, 1),
    (0, "Fall_FeatherFlutter_Cam00", 1, -1),
    # 14 Reference Flight (2026-12-13, after a reference film): Organic / Soft / Dynamic; the Earth steady, no rain
    (42, "Ref_Organic", 2, 0), (40, "Ref_Soft", 2, 0), (41, "Ref_Dynamic", 2, 0),
    # 15 Flythrough (2026-12-13, the user's "疾走感" spec): C Rhythmic first, then A Dynamic and B Organic; the Earth
    # steady, things floating down (FeatherFlutter: the user's choice for this camera)
    (52, "Fly_C_Rhythmic", 1, 0), (50, "Fly_A_Dynamic", 1, 0), (51, "Fly_B_Organic", 1, 0),
]
# made before the Earth's pace was added (2026-12-13); removed when the Arc ones are made again
OLD_ARC = ["Arc_A_SoftOrganic", "Arc_B_Rhythmic", "Arc_C_Dreamy", "Arc_D_Playful"]

eal = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def log(msg):
    unreal.log("##SPROUTCAM " + msg)


def find_level_actors():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cam, director = None, None
    for a in eas.get_all_level_actors():
        if a.get_actor_label() == "SproutCam_v5":
            cam = a
        elif isinstance(a, unreal.SproutRollDirector):
            director = a
    return cam, director


def key(channel, frame, value, interp):
    channel.add_key(unreal.FrameNumber(int(frame)), float(value), 0.0, unreal.MovieSceneTimeUnit.DISPLAY_RATE, interp)


def float_track(binding, label, path):
    t = binding.add_track(unreal.MovieSceneFloatTrack)
    t.set_property_name_and_path(label, path)
    s = t.add_section()
    s.set_range(0, FRAMES)
    return s.get_all_channels()[0]


def build_sequence(path, preset, fall, pace, cam, director):
    """As setup_sprout_v5.py's sequence, plus the camera number keyed on the director (so the objects that fall in
    front of the lens follow this camera, too)."""
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    name, folder = path.split("/")[-1], "/".join(path.split("/")[:-1])
    seq = tools.create_asset(name, folder, unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(FRAMES)
    seq.set_work_range_start(0.0)
    seq.set_work_range_end(float(SECONDS))
    seq.set_view_range_start(0.0)
    seq.set_view_range_end(float(SECONDS))
    linear = unreal.MovieSceneKeyInterpolation.LINEAR
    const = unreal.MovieSceneKeyInterpolation.CONSTANT

    db = seq.add_possessable(director)
    ch = float_track(db, "TimelineSeconds", "TimelineSeconds")
    key(ch, 0, 0.0, linear)
    key(ch, FRAMES, float(SECONDS), linear)
    ck = float_track(db, "CameraPresetKey", "CameraPresetKey")
    key(ck, 0, float(preset), const)
    if fall >= 0:                                # the fall mode (the plan is laid out again for it)
        fk = float_track(db, "FallModeKey", "FallModeKey")
        key(fk, 0, float(fall), const)
    if pace >= 0:                                # the Earth's pace with the Arc camera (the plan is laid out again for it)
        pk = float_track(db, "EarthPaceKey", "EarthPaceKey")
        key(pk, 0, float(pace), const)

    cb = seq.add_possessable(cam)
    tr = cb.add_track(unreal.MovieScene3DTransformTrack)
    sec = tr.add_section()
    sec.set_range(0, FRAMES)
    chans = {c.get_name(): c for c in sec.get_all_channels()}

    def chan(prefix):
        for n in sorted(chans.keys()):
            if n.startswith(prefix):
                return chans[n]
        raise RuntimeError("channel " + prefix)

    lx, ly, lz = chan("Location.X"), chan("Location.Y"), chan("Location.Z")
    rx, ry, rz = chan("Rotation.X"), chan("Rotation.Y"), chan("Rotation.Z")
    prev = None
    cut_frame = int(round(director.get_editor_property("poster_cut_time") * FPS))
    white_frame = int(math.ceil(director.get_editor_property("white_fade_end") * FPS))
    steps = []                                   # how far the camera moves / turns from frame to frame (before the white)
    last_loc, last_fwd, last_up = None, None, None
    for f in range(FRAMES + 1):
        loc, rot = director.get_camera_pose_at(f / float(FPS))
        fwd, up = rot.get_forward_vector(), rot.get_up_vector()
        if last_loc is not None and f <= white_frame and f != cut_frame:
            turn = math.degrees(math.acos(max(-1.0, min(1.0, fwd.dot(last_fwd)))))
            spin = math.degrees(math.acos(max(-1.0, min(1.0, up.dot(last_up)))))      # also catches a roll round the view
            steps.append(((loc - last_loc).length(), max(turn, spin), f))
        last_loc, last_fwd, last_up = loc, fwd, up
        r = [rot.roll, rot.pitch, rot.yaw]
        if prev is not None:                       # keep every angle continuous (no 360-degree spins between keys)
            for i in range(3):
                while r[i] - prev[i] > 180.0:
                    r[i] -= 360.0
                while r[i] - prev[i] < -180.0:
                    r[i] += 360.0
        prev = r
        key(lx, f, loc.x, linear)
        key(ly, f, loc.y, linear)
        key(lz, f, loc.z, linear)
        key(rx, f, r[0], linear)
        key(ry, f, r[1], linear)
        key(rz, f, r[2], linear)
    for c in (chan("Scale.X"), chan("Scale.Y"), chan("Scale.Z")):
        key(c, 0, 1.0, linear)
    # smoothness check: the biggest move and turn in one frame, and the biggest change of speed (a jolt)
    mv = max(steps, key=lambda x: x[0])
    tn = max(steps, key=lambda x: x[1])
    jolt = max(((abs(steps[i][0] - steps[i - 1][0]), steps[i][2]) for i in range(1, len(steps))), key=lambda x: x[0])
    log("%s smooth: max move %.1f cm/frame (frame %d), max turn %.2f deg/frame (frame %d), max speed change %.1f cm/frame (frame %d)"
        % (path.split("/")[-1], mv[0], mv[2], tn[1], tn[2], jolt[0], jolt[1]))

    ccb = seq.add_possessable(cam.get_cine_camera_component())
    fl = float_track(ccb, "Current Focal Length", "CurrentFocalLength")
    so = float_track(ccb, "Sensor Vertical Offset", "Filmback.SensorVerticalOffset")
    for f in range(FRAMES + 1):                  # every frame (the lens can change smoothly between camera modes)
        focal, off = director.get_lens_at(f / float(FPS))
        key(fl, f, focal, const)
        key(so, f, off, const)

    fd = float_track(ccb, "Manual Focus Distance (Focus Distance)", "FocusSettings.ManualFocusDistance")
    ap = float_track(ccb, "Current Aperture", "CurrentAperture")
    eb = float_track(ccb, "Exposure Compensation", "PostProcessSettings.AutoExposureBias")
    cc = cam.get_cine_camera_component()
    pp = cc.get_editor_property("post_process_settings")
    b0 = pp.get_editor_property("auto_exposure_bias")
    a0 = max(0.5, cc.get_editor_property("current_aperture"))
    for f in range(FRAMES + 1):
        dist, fnum = director.get_focus_at(f / float(FPS))
        key(fd, f, dist, linear)
        key(ap, f, fnum, linear)
        key(eb, f, b0 + EXPOSURE_LIFT + 2.0 * math.log(fnum / a0, 2.0), linear)

    cut = seq.add_track(unreal.MovieSceneCameraCutTrack)
    edges = [0, int(round(director.get_editor_property("poster_cut_time") * FPS)), FRAMES]
    for a_, b_ in zip(edges[:-1], edges[1:]):
        cs = cut.add_section()
        cs.set_range(a_, b_)
        cs.set_camera_binding_id(seq.get_binding_id(cb))

    tr_ = seq.get_tick_resolution()
    tick = float(tr_.numerator) / float(tr_.denominator)
    marks = dict(director.get_key_event_times())
    marks.update(director.get_camera_shot_times())
    for label, sec_t in sorted(marks.items(), key=lambda kv: kv[1]):
        mf = unreal.MovieSceneMarkedFrame()
        mf.set_editor_property("frame_number", unreal.FrameNumber(int(round(sec_t * tick))))
        mf.set_editor_property("label", "%s (%.2fs)" % (label, sec_t))
        seq.add_marked_frame(mf)
    eal.save_asset(path, only_if_is_dirty=False)
    return seq


def make_mrq():
    path = FOLDER + "/MRQ_Sprout_v5_CamDraft"
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    cfg = eal.duplicate_asset(SRC_MRQ, path)
    out = cfg.find_or_add_setting_by_class(unreal.MoviePipelineOutputSetting)
    dpath = unreal.DirectoryPath()
    dpath.set_editor_property("path", OUT_DIR)
    out.set_editor_property("output_directory", dpath)
    # the sequence name in the file name where the renderer knows it (the editor's queue; it is empty in a command-line render)
    out.set_editor_property("file_name_format", "SPROUT_v5_{sequence_name}.{frame_number}")
    out.set_editor_property("use_custom_playback_range", True)
    out.set_editor_property("custom_start_frame", 0)
    out.set_editor_property("custom_end_frame", DRAFT_END)
    eal.save_asset(path, only_if_is_dirty=False)
    log("created %s -> %s (frames 0-%d)" % (path, OUT_DIR, DRAFT_END - 1))


def main():
    unreal.EditorLoadingAndSavingUtils.load_map(LEVEL)
    cam, director = find_level_actors()
    if not director or not cam:
        raise RuntimeError("level has no camera / director (run setup_sprout_v5.py first)")
    if not eal.does_directory_exist(FOLDER):
        eal.make_directory(FOLDER)
    director.call_method("RebuildPlan")
    only = os.environ.get("SPROUT_CAM_ONLY", "").strip()
    wanted = set(x.strip() for x in only.split(",") if x.strip()) if only else None
    try:
        for preset, name, fall, pace in PRESETS:
            if wanted is not None and str(preset) not in wanted and name not in wanted:
                continue
            if 30 <= preset <= 33:
                for old in OLD_ARC:
                    if eal.does_asset_exist(FOLDER + "/LS_Sprout_v5_" + old):
                        eal.delete_asset(FOLDER + "/LS_Sprout_v5_" + old)
                        log("removed the old " + old)
            director.set_editor_property("camera_preset_key", float(preset))
            director.set_editor_property("fall_mode_key", float(fall))
            director.set_editor_property("earth_pace_key", float(pace))
            build_sequence(FOLDER + "/LS_Sprout_v5_" + name, preset, fall, pace, cam, director)
            for t in (4.0, 8.0, 12.0, 16.0, 20.0):
                log("%s  %s" % (name, director.describe_camera_at(t)))
            log("created " + name)
    finally:
        director.set_editor_property("camera_preset_key", -1.0)      # (the level is not saved anyway)
        director.set_editor_property("fall_mode_key", -1.0)
        director.set_editor_property("earth_pace_key", -1.0)
    make_mrq()
    log("DONE")


main()
