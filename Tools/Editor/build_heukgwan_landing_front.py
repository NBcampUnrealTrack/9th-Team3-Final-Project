"""Author the ground projection for Heukgwan's entrance (run in the Unreal Editor)."""
import unreal


FOLDER = "/Game/Knight/Cinematics/Intros"
NAME = "M_Intro_Heukgwan_LandingFront"
NOISE = "/Game/Knight/Creatures/Heukgwan/VFX/Textures/T_Heukgwan_FogNoise"
GRAPH = """
float2 offset = Position.xy - Contact.xy;
float2 p = float2(dot(offset, Heading.xy), dot(offset, float2(-Heading.y, Heading.x)));
// Limit the projection to upward-facing surfaces near the impact plane.
// Low airborne claws and the player's upright armour should retain their own material.
float3 n = cross(ddx(Position), ddy(Position));
float ground = smoothstep(.58, .91, abs(n.z) / max(length(n), .0001))
             * (1. - smoothstep(68., 150., abs(Position.z - Contact.z)));
if (ContactAge < 0)
{
    // The descending wings move their shadow onto the empty landing mark.
    float proximity = smoothstep(-1.05, -0.015, ContactAge);
    p.x += lerp(700., 80., proximity);
    p /= lerp(.40, 1., proximity);
    float body = length(p / float2(530., 235.));
    float wing = length(float2((p.x + abs(p.y) * .18) / 250., (abs(p.y) - 410.) / 670.));
    float shade = (1. - smoothstep(.48, 1.2, min(body, wing))) * proximity;
    return float4(.016, .018, .024, .54 * shade * ground);
}
float range = length(p);
float noise = Texture2DSample(Grain, GrainSampler, p * .0019).r;
float fine = Texture2DSample(Grain, GrainSampler, p * .0063 + float2(.27, .12)).r;
float front = Radius + (noise - .5) * 235. + (fine - .5) * 65.;
float behind = front - range;
float compression = smoothstep(-92., 15., behind) * (1. - smoothstep(45., 310., behind));
float towardsPlayer = smoothstep(-.3, .88, p.x / max(1., range));
float travelFade = 1. - smoothstep(Reach - 20., Reach + 435., Radius);
float ash = saturate(.27 + .71 * noise + .25 * fine);
float amount = compression * ash * lerp(.42, .83, towardsPlayer)
             * travelFade * smoothstep(0., .08, ContactAge);
return float4(lerp(float3(.112, .096, .096), float3(.37, .30, .266), ash), amount * ground);
"""


def build():
    edit = unreal.MaterialEditingLibrary
    assets = unreal.EditorAssetLibrary
    mat = unreal.load_asset(FOLDER + "/" + NAME) if assets.does_asset_exist(FOLDER + "/" + NAME) else None
    if not mat:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    edit.delete_all_material_expressions(mat)
    def node(kind, x, y):
        return edit.create_material_expression(mat, kind, x, y)

    paint = node(unreal.MaterialExpressionCustom, -350, 0)
    paint.set_editor_property("description", "Airborne shadow and grounded dust pressure front")
    paint.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    paint.set_editor_property("code", GRAPH)
    params = [("Position", unreal.MaterialExpressionWorldPosition),
              ("Grain", unreal.MaterialExpressionTextureObject),
              ("Contact", unreal.MaterialExpressionVectorParameter),
              ("Heading", unreal.MaterialExpressionVectorParameter),
              ("Reach", unreal.MaterialExpressionScalarParameter),
              ("Radius", unreal.MaterialExpressionScalarParameter),
              ("ContactAge", unreal.MaterialExpressionScalarParameter)]
    inputs = []
    for name, _ in params:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    paint.set_editor_property("inputs", inputs)
    for index, (name, kind) in enumerate(params):
        n = node(kind, -800, -300 + index * 125)
        if name == "Grain":
            n.set_editor_property("texture", unreal.load_asset(NOISE))
            n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        elif name != "Position":
            n.set_editor_property("parameter_name", name)
        assert edit.connect_material_expressions(n, "", paint, name), name
    for y, prop, alpha in [(0, unreal.MaterialProperty.MP_BASE_COLOR, False),
                           (150, unreal.MaterialProperty.MP_OPACITY, True)]:
        mask = node(unreal.MaterialExpressionComponentMask, -80, y)
        for channel in "rgb":
            mask.set_editor_property(channel, not alpha)
        mask.set_editor_property("a", alpha)
        assert edit.connect_material_expressions(paint, "", mask, "")
        assert edit.connect_material_property(mask, "", prop)
    edit.recompile_material(mat)
    assert assets.save_loaded_asset(mat, False)
    return mat


if __name__ == "__main__":
    build()
