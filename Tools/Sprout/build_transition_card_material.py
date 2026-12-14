"""Build the screen-space compositor for the Drift transition card in UE."""
import traceback

import unreal as u

FOLDER = "/Game/Sprout/V5/Drift"
NAME = "M_SproutTransitionCard"
EDIT = u.MaterialEditingLibrary


def build():
    path = f"{FOLDER}/{NAME}"
    if u.EditorAssetLibrary.does_asset_exist(path):
        return
    mat = u.AssetToolsHelpers.get_asset_tools().create_asset(
        NAME, FOLDER, u.Material, u.MaterialFactoryNew()
    )
    mat.set_editor_property("material_domain", u.MaterialDomain.MD_POST_PROCESS)
    mat.set_editor_property("blendable_location", u.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

    def node(kind, name, y, **properties):
        expr = EDIT.create_material_expression(mat, kind, -500, y)
        for key, value in properties.items():
            expr.set_editor_property(key, value)
        inputs.append((name, expr, ""))
        return expr

    inputs = []
    node(u.MaterialExpressionSceneTexture, "Scene", 0,
         scene_texture_id=u.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    node(u.MaterialExpressionScreenPosition, "UV", 150)
    inputs[-1] = ("UV", inputs[-1][1], "ViewportUV")
    node(u.MaterialExpressionViewSize, "ViewPixels", 300)
    node(u.MaterialExpressionTextureObjectParameter, "Artwork", 450,
         parameter_name="Artwork", texture=u.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    for y, name, value in (
        (600, "Placement", (0.5, 0.45, 0.76, 1.0)),
        (750, "Background", (1.0, 1.0, 1.0, 1.0)),
        (900, "TextColor", (0.16, 0.16, 0.16, 1.0)),
    ):
        node(u.MaterialExpressionVectorParameter, name, y,
             parameter_name=name, default_value=u.LinearColor(*value))
    for y, name, value in ((1050, "CardOpacity", 0.0), (1200, "HasArtwork", 0.0),
                           (1350, "IsTextMask", 0.0), (1500, "ArtworkAspect", 1.0)):
        node(u.MaterialExpressionScalarParameter, name, y, parameter_name=name, default_value=value)

    composite = EDIT.create_material_expression(mat, u.MaterialExpressionCustom, 0, 350)
    slots = []
    for name, _, _ in inputs:
        slot = u.CustomInput()
        slot.set_editor_property("input_name", name)
        slots.append(slot)
    composite.set_editor_property("inputs", slots)
    composite.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT3)
    composite.set_editor_property("description", "Composite card in viewport coordinates")
    composite.set_editor_property("code", """
float3 Card = Background.rgb;
if (HasArtwork > 0.5 && Placement.z > 0.0001)
{
    float ViewAspect = ViewPixels.x / max(1.0, ViewPixels.y);
    float2 ArtworkSize = float2(Placement.z, Placement.z * ViewAspect / max(0.001, ArtworkAspect));
    float2 ArtworkUV = (UV.xy - Placement.xy) / ArtworkSize + 0.5;
    float4 Pixel = Texture2DSample(Artwork, ArtworkSampler, saturate(ArtworkUV));
    float Inside = all(ArtworkUV >= 0.0) && all(ArtworkUV <= 1.0);
    float Coverage = IsTextMask > 0.5 ? Pixel.r : Pixel.a;
    Card = lerp(Card, IsTextMask > 0.5 ? TextColor.rgb : Pixel.rgb, Coverage * Inside);
}
return lerp(Scene.rgb, Card, saturate(CardOpacity));
""")
    for name, expr, output in inputs:
        assert EDIT.connect_material_expressions(expr, output, composite, name), name
    assert EDIT.connect_material_property(composite, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
    EDIT.recompile_material(mat)
    assert u.EditorAssetLibrary.save_loaded_asset(mat, only_if_is_dirty=False)
    u.log(f"SPROUT_CARD_MATERIAL COMPLETE {path}")


if __name__ == "__main__":
    try:
        build()
    except Exception:
        u.log_error(traceback.format_exc())
    finally:
        u.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
