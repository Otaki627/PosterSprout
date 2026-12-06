"""Soft body (water balloon) assets for MyProject4 (UE 5.6). Safe to re-run.

Run with the editor closed:
  UnrealEditor-Cmd.exe MyProject4.uproject -run=pythonscript -script=<this file> -unattended -nullrhi

Creates (never edits M_Clay_Master or the original material instances):
  /Game/SoftBody/MF_SoftBodyDeformation    material function: WPO from Custom Primitive Data 0-27
  /Game/SoftBody/M_Clay_Master_Soft        copy of M_Clay_Master with the function in World Position Offset
  /Game/SoftBody/Materials/MI_*_Soft       copies of every M_Clay_Master instance, re-parented to the soft master
  /Game/SoftBody/DA_SoftBodyMaterials      original -> soft table used by USoftBodyComponent
  /Game/SoftBody/BP_SoftBodyActor          Blueprint child of ASoftBodyActor (pick a mesh and a preset)
  /Game/SoftBody/SoftBodyTest              test map (floor, walls, ramp, lights, ASoftBodyTestSpawner)
Set SOFTBODY_REBUILD=1 to recreate everything.
"""
import os
import unreal

REBUILD = os.environ.get("SOFTBODY_REBUILD", "") == "1"
FOLDER = "/Game/SoftBody"
MAT_FOLDER = FOLDER + "/Materials"
MF_PATH = FOLDER + "/MF_SoftBodyDeformation"
SRC_MASTER = "/Game/ClayAssets/Materials/M_Clay_Master"
SOFT_MASTER = FOLDER + "/M_Clay_Master_Soft"
LIB_PATH = FOLDER + "/DA_SoftBodyMaterials"
BP_PATH = FOLDER + "/BP_SoftBodyActor"
TEST_MAP = FOLDER + "/SoftBodyTest"
CLAY_MI_FOLDER = "/Game/ClayAssets/Materials"
TEST_MESHES = ["SM_Mic_Volvox", "SM_Mic_PinkBlobCell", "SM_Ngt_OrangeBear", "SM_Dia_EyeDisc", "SM_Mic_SunOrb", "SM_Ngt_YellowBunny",
               "SM_Dia_Triangle", "SM_Mic_JellyBellBlue", "SM_Mic_Tardigrade", "SM_Ngt_GreenPod", "SM_Mic_FishEgg", "SM_Dia_NaviculaBoat"]

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

HLSL = r"""
// Soft body deformation (USoftBodyComponent writes Custom Primitive Data 0-27; all zero = no change)
float3 q = P - S3;
float3 off = float3(dot(S0, q), dot(S1, q), dot(S2, q));       // squash & stretch matrix (M - I) about the pivot
float R = max(S0w, 1.0);
float3 r = P - S4;                                               // from the visual centre
off += r * S1w;                                                  // breathing: the skin swells and shrinks
float Hs = S6w > 0.0 ? S6w : R;                                // wind (grass): measured from the base instead of the size
float h = saturate(r.z / Hs * 0.5 + 0.5);
off += S5 * (h * h);                                             // liquid lag: the top moves most, the bottom stays
if (S6w > 0.0)                                                   // grass bends instead of stretching: the leaning tip comes down
{
    float s2 = dot(S5.xy, S5.xy);
    off.z -= min(s2 * h * h * h / (3.0 * Hs), 1.2 * Hs * h);
}
float d = length(r - S6) / R;
off += Nrm * (S2w * R * sin(S3w - 6.2831853 * S4w * d));        // ripple travelling out from the impact point
return off * S5w;
"""


def log(msg):
    unreal.log("##SOFTBODY " + msg)


def fresh(path):
    if eal.does_asset_exist(path):
        if not REBUILD:
            return False
        eal.delete_asset(path)
    return True


def make_function():
    if not fresh(MF_PATH):
        return eal.load_asset(MF_PATH)
    mf = tools.create_asset("MF_SoftBodyDeformation", FOLDER, unreal.MaterialFunction, unreal.MaterialFunctionFactoryNew())
    mf.set_editor_property("description", "Pseudo soft body: squash/stretch, breathing, liquid lag and ripples from Custom Primitive Data 0-27 (USoftBodyComponent). Add its output to World Position Offset.")
    mf.set_editor_property("expose_to_library", True)
    new = lambda cls, x, y: mel.create_material_expression_in_function(mf, cls, x, y)

    inp = new(unreal.MaterialExpressionFunctionInput, -900, -300)
    inp.set_editor_property("input_name", "ExistingWPO")
    inp.set_editor_property("description", "The material's own World Position Offset (optional)")
    inp.set_editor_property("input_type", unreal.FunctionInputType.FUNCTION_INPUT_VECTOR3)
    inp.set_editor_property("use_preview_value_as_default", True)
    try:
        inp.set_editor_property("preview_value", unreal.Vector4(0.0, 0.0, 0.0, 0.0))
    except Exception as ex:   # the default is already zero
        log("preview_value left at default: %s" % ex)

    wp = new(unreal.MaterialExpressionWorldPosition, -900, 0)
    op = new(unreal.MaterialExpressionObjectPositionWS, -900, 120)
    sub = new(unreal.MaterialExpressionSubtract, -700, 50)
    mel.connect_material_expressions(wp, "", sub, "A")
    mel.connect_material_expressions(op, "", sub, "B")
    nrm = new(unreal.MaterialExpressionVertexNormalWS, -700, 200)

    custom = new(unreal.MaterialExpressionCustom, -300, 0)
    names = ["P", "Nrm"]
    for i in range(7):
        names += ["S%d" % i, "S%dw" % i]
    ins = []
    for n in names:
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", n)
        ins.append(ci)
    custom.set_editor_property("inputs", ins)
    custom.set_editor_property("code", HLSL)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property("description", "SoftBody")
    mel.connect_material_expressions(sub, "", custom, "P")
    mel.connect_material_expressions(nrm, "", custom, "Nrm")

    for i in range(7):
        p = new(unreal.MaterialExpressionVectorParameter, -700, 350 + i * 170)
        p.set_editor_property("parameter_name", "SoftBody_SB%d" % i)
        p.set_editor_property("group", "SoftBody (Custom Primitive Data)")
        p.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 0))
        p.set_editor_property("use_custom_primitive_data", True)
        p.set_editor_property("primitive_data_index", i * 4)
        mel.connect_material_expressions(p, "", custom, "S%d" % i)
        mel.connect_material_expressions(p, "A", custom, "S%dw" % i)

    add = new(unreal.MaterialExpressionAdd, 0, -100)
    mel.connect_material_expressions(inp, "", add, "A")
    mel.connect_material_expressions(custom, "", add, "B")
    out = new(unreal.MaterialExpressionFunctionOutput, 200, -100)
    out.set_editor_property("output_name", "WorldPositionOffset")
    mel.connect_material_expressions(add, "", out, "")
    mel.update_material_function(mf)
    eal.save_asset(MF_PATH, only_if_is_dirty=False)
    log("created " + MF_PATH)
    return mf


def make_soft_master(mf):
    if not fresh(SOFT_MASTER):
        return eal.load_asset(SOFT_MASTER)
    mat = eal.duplicate_asset(SRC_MASTER, SOFT_MASTER)
    call = mel.create_material_expression(mat, unreal.MaterialExpressionMaterialFunctionCall, -600, 900)
    call.set_editor_property("material_function", mf)
    existing = mel.get_material_property_input_node(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    if existing:
        mel.connect_material_expressions(existing, mel.get_material_property_input_node_output_name(mat, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET), call, "ExistingWPO")
        log("kept the existing WPO through ExistingWPO")
    mel.connect_material_property(call, "WorldPositionOffset", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    mel.recompile_material(mat)
    eal.save_asset(SOFT_MASTER, only_if_is_dirty=False)
    log("created " + SOFT_MASTER)
    return mat


def make_variants(src_master, soft_master):
    variants = {}
    made = 0
    for path in eal.list_assets(CLAY_MI_FOLDER, recursive=True, include_folder=False):
        mi = eal.load_asset(path)
        if not isinstance(mi, unreal.MaterialInstanceConstant):
            continue
        if mi.get_base_material() != src_master:
            continue
        name = mi.get_name() + "_Soft"
        dst = MAT_FOLDER + "/" + name
        if eal.does_asset_exist(dst) and not REBUILD:
            soft = eal.load_asset(dst)
        else:
            if eal.does_asset_exist(dst):
                eal.delete_asset(dst)
            soft = eal.duplicate_asset(mi.get_path_name().split(".")[0], dst)
            if mi.get_editor_property("parent") != src_master:
                log("note: %s has an intermediate parent; re-parented straight to the soft master" % mi.get_name())
            mel.set_material_instance_parent(soft, soft_master)
            mel.update_material_instance(soft)
            eal.save_asset(dst, only_if_is_dirty=False)
            made += 1
        variants[mi] = soft
    log("soft material instances: %d (new %d)" % (len(variants), made))
    return variants


def make_library(variants, src_master, soft_master):
    if eal.does_asset_exist(LIB_PATH):
        lib = eal.load_asset(LIB_PATH)
    else:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property("data_asset_class", unreal.SoftBodyMaterialLibrary)
        lib = tools.create_asset("DA_SoftBodyMaterials", FOLDER, unreal.SoftBodyMaterialLibrary, factory)
    lib.set_editor_property("variants", variants)
    lib.set_editor_property("soft_master", soft_master)
    lib.set_editor_property("source_master", src_master)
    eal.save_asset(LIB_PATH, only_if_is_dirty=False)
    log("library %s entries=%d" % (LIB_PATH, len(variants)))
    return lib


def make_blueprint():
    if not fresh(BP_PATH):
        return eal.load_asset(BP_PATH)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", unreal.SoftBodyActor)
    bp = tools.create_asset("BP_SoftBodyActor", FOLDER, unreal.Blueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    eal.save_asset(BP_PATH, only_if_is_dirty=False)
    log("created " + BP_PATH)
    return bp


def find_meshes(names):
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    by_name = {}
    for a in reg.get_assets_by_class(unreal.TopLevelAssetPath("/Script/Engine", "StaticMesh"), True):
        by_name[str(a.asset_name)] = a
    out = []
    for n in names:
        if n in by_name:
            out.append(by_name[n].get_asset())
        else:
            log("test mesh not found: " + n)
    return out


def cube_actor(eas, cube, label, loc, scale, rot=unreal.Rotator(0, 0, 0)):
    a = eas.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot)
    a.set_actor_label(label)
    c = a.static_mesh_component
    c.set_static_mesh(cube)
    a.set_actor_scale3d(scale)
    return a


def make_test_map(bp):
    if eal.does_asset_exist(TEST_MAP):
        if not REBUILD:
            log("keep " + TEST_MAP)
            return
        eal.delete_asset(TEST_MAP)
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not les.new_level(TEST_MAP):
        raise RuntimeError("new_level failed")
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    cube = eal.load_asset("/Engine/BasicShapes/Cube")

    cube_actor(eas, cube, "Floor", unreal.Vector(0, 0, -50), unreal.Vector(44, 30, 1))
    cube_actor(eas, cube, "Wall_Left", unreal.Vector(0, -1170, 200), unreal.Vector(26, 0.4, 4))
    cube_actor(eas, cube, "Wall_Right", unreal.Vector(0, 1170, 200), unreal.Vector(26, 0.4, 4))
    cube_actor(eas, cube, "Ramp", unreal.Vector(950, 0, 230), unreal.Vector(13, 9, 0.4), unreal.Rotator(0, 22, 0))

    sun = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 1000), unreal.Rotator(0, -50, 35))
    sun.set_actor_label("Sun")
    try:
        sun.light_component.set_editor_property("atmosphere_sun_light", True)
    except Exception:
        pass
    sky = eas.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 600), unreal.Rotator(0, 0, 0))
    sky.set_actor_label("SkyLight")
    sky.light_component.set_editor_property("real_time_capture", True)
    eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0)).set_actor_label("SkyAtmosphere")

    spawner = eas.spawn_actor_from_class(unreal.SoftBodyTestSpawner, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    spawner.set_actor_label("SoftBodyTestSpawner")
    spawner.set_editor_property("meshes", find_meshes(TEST_MESHES))
    spawner.set_editor_property("soft_body_class", bp.generated_class())

    world = unreal.EditorLevelLibrary.get_editor_world()
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, TEST_MAP):
        raise RuntimeError("save_map failed")
    log("created " + TEST_MAP)


def main():
    if not eal.does_directory_exist(MAT_FOLDER):
        eal.make_directory(MAT_FOLDER)
    src = eal.load_asset(SRC_MASTER)
    mf = make_function()
    soft = make_soft_master(mf)
    variants = make_variants(src, soft)
    make_library(variants, src, soft)
    bp = make_blueprint()
    make_test_map(bp)
    log("DONE")


main()
