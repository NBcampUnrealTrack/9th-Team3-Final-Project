"""패링 예고 머티리얼 세 개를 만든다(있으면 다시 만든다). UknightParryTellSubsystem이 쓴다.

- M_Monster_ParryGlow: 부위에 겹치는 둥근 빛 무리. 가운데는 흰빛에 가까운 심지, 바깥으로 주황 → 빨강으로 식는다.
- M_Monster_ParryFlare: 퍼펙트 가드 판정 시간에 들어서는 순간 가로로 번쩍이는 줄기.
- M_Monster_ParryHeat: 몬스터 몸에 덧씌우는 오버레이. 부위 둘레 피부가 안에서부터 달아오르고 금이 간 듯 빛난다.

빛 무리는 깊이 판정을 켜 두고(몸 뒤에서는 가려진다. 줄기만 끈다) 카메라 쪽으로 Push(cm)만큼 당겨 그려서
부위 표면에 붙은 스티커처럼 보이지 않게 한다. 가장자리는 깊이 페이드로 몸과 부드럽게 만난다.

실행: UnrealEditor-Cmd.exe knight.uproject -run=pythonscript -script=<이 파일>
"""
import unreal

PATH = '/Game/Knight/Creatures/Shared/Effects'
MEL = unreal.MaterialEditingLibrary
L = lambda s: unreal.log_warning('PG| ' + str(s))

CORE = unreal.LinearColor(1.0, 0.82, 0.55, 1.0)
HOT = unreal.LinearColor(1.0, 0.32, 0.04, 1.0)
RED = unreal.LinearColor(1.0, 0.05, 0.02, 1.0)


def fresh(name, blend):
    full = '%s/%s' % (PATH, name)
    if unreal.EditorAssetLibrary.does_asset_exist(full):
        mat = unreal.load_asset(full)
        MEL.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, PATH, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property('blend_mode', blend)
    mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
    return mat


class G:
    """작은 그래프 도우미."""

    def __init__(self, mat):
        self.mat = mat
        self.y = 0

    def node(self, cls, **props):
        self.y += 90
        n = MEL.create_material_expression(self.mat, cls, -400 - (self.y // 900) * 300, self.y % 900)
        for k, v in props.items():
            n.set_editor_property(k, v)
        return n

    def link(self, a, b, pin=''):
        if not MEL.connect_material_expressions(a, '', b, pin):
            L('link failed %s -> %s.%s' % (a.get_class().get_name(), b.get_class().get_name(), pin))
        return b

    def op(self, cls, a, b=None, **props):
        n = self.node(cls, **props)
        pins = ('A', 'B')
        if cls in (unreal.MaterialExpressionPower,):
            pins = ('Base', 'Exponent')
        if b is None:
            self.link(a, n, pins[0] if cls not in (unreal.MaterialExpressionOneMinus, unreal.MaterialExpressionSaturate,
                                                  unreal.MaterialExpressionAbs, unreal.MaterialExpressionNormalize,
                                                  unreal.MaterialExpressionComponentMask) else '')
        else:
            self.link(a, n, pins[0])
            self.link(b, n, pins[1])
        return n

    def mul(self, a, b=None, k=None):
        return self.op(unreal.MaterialExpressionMultiply, a, b, **({'const_b': k} if k is not None else {}))

    def add(self, a, b):
        return self.op(unreal.MaterialExpressionAdd, a, b)

    def pow(self, a, e):
        return self.op(unreal.MaterialExpressionPower, a, const_exponent=e)

    def color(self, c):
        return self.node(unreal.MaterialExpressionConstant3Vector, constant=c)

    def lerp(self, a, b, alpha):
        n = self.node(unreal.MaterialExpressionLinearInterpolate)
        self.link(a, n, 'A'); self.link(b, n, 'B'); self.link(alpha, n, 'Alpha')
        return n

    def scalar(self, name, value):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)

    def vector(self, name, value):
        return self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name, default_value=value)

    def falloff(self, uv_axis_mask=None):
        """UV 가운데 1, 가장자리 0. uv_axis_mask가 'r'이나 'g'이면 그 축만 본다."""
        uv = self.node(unreal.MaterialExpressionTextureCoordinate)
        half = self.node(unreal.MaterialExpressionConstant2Vector, r=0.5, g=0.5)
        if uv_axis_mask:
            m = self.node(unreal.MaterialExpressionComponentMask, r=uv_axis_mask == 'r', g=uv_axis_mask == 'g', b=False, a=False)
            self.link(uv, m)
            d = self.op(unreal.MaterialExpressionAbs, self.op(unreal.MaterialExpressionSubtract, m, None, const_b=0.5))
        else:
            d = self.node(unreal.MaterialExpressionDistance)
            self.link(uv, d, 'A'); self.link(half, d, 'B')
        return self.op(unreal.MaterialExpressionSaturate, self.op(unreal.MaterialExpressionOneMinus, self.mul(d, k=2.0)))

    def camera_push(self):
        """카메라 쪽으로 Push(cm)만큼 당기는 WPO."""
        cam = self.node(unreal.MaterialExpressionCameraPositionWS)
        pos = self.node(unreal.MaterialExpressionWorldPosition)
        to_cam = self.op(unreal.MaterialExpressionNormalize, self.op(unreal.MaterialExpressionSubtract, cam, pos))
        return self.mul(to_cam, self.scalar('Push', 40.0))

    def depth_soft(self):
        return self.node(unreal.MaterialExpressionDepthFade, fade_distance_default=25.0)


def finish(mat, emissive, wpo=None):
    MEL.connect_material_property(emissive, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    if wpo:
        MEL.connect_material_property(wpo, '', unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    MEL.recompile_material(mat)
    L('saved %s %s' % (mat.get_name(), unreal.EditorAssetLibrary.save_loaded_asset(mat, False)))


def sprite(mat):
    mat.set_editor_property('disable_depth_test', False)
    mat.set_editor_property('two_sided', True)


# --- 빛 무리 ---
mat = fresh('M_Monster_ParryGlow', unreal.BlendMode.BLEND_ADDITIVE)
sprite(mat)
g = G(mat)
r = g.falloff()
outer = g.mul(g.vector('Color', RED), g.pow(r, 1.8))
mid = g.mul(g.color(HOT), g.pow(r, 4.5))
core = g.mul(g.color(CORE), g.mul(g.pow(r, 14.0), k=1.6))
glow = g.add(g.add(outer, mid), core)
finish(mat, g.mul(g.mul(glow, g.scalar('Intensity', 1.0)), g.depth_soft()), g.camera_push())

# --- 가로 줄기 ---
mat = fresh('M_Monster_ParryFlare', unreal.BlendMode.BLEND_ADDITIVE)
sprite(mat)
# 줄기는 판정 시간에 들어서는 순간만 짧게 번쩍이므로, 부위가 몸 뒤에 있어도 보이게 깊이 판정을 끈다.
mat.set_editor_property('disable_depth_test', True)
g = G(mat)
# 빌보드의 V축이 화면 가로라서 V를 따라 길게, U를 따라 가늘게 그린다.
along = g.pow(g.falloff('g'), 2.0)
across = g.pow(g.falloff('r'), 5.0)
shape = g.mul(along, across)
tint = g.lerp(g.vector('Color', RED), g.color(CORE), g.pow(across, 3.0))
finish(mat, g.mul(g.mul(g.mul(tint, shape), g.scalar('Intensity', 1.0)), g.depth_soft()), g.camera_push())

# --- 피부 발열 오버레이 ---
mat = fresh('M_Monster_ParryHeat', unreal.BlendMode.BLEND_ADDITIVE)
g = G(mat)
pos = g.node(unreal.MaterialExpressionWorldPosition)
radius = g.scalar('Radius', 60.0)
mask = None
for i in range(3):
    d = g.node(unreal.MaterialExpressionDistance)
    g.link(pos, d, 'A'); g.link(g.vector('HeatPos%d' % i, unreal.LinearColor(0, 0, -1.0e7, 0)), d, 'B')
    near = g.pow(g.op(unreal.MaterialExpressionSaturate, g.op(unreal.MaterialExpressionOneMinus,
                                                                g.op(unreal.MaterialExpressionDivide, d, radius))), 2.0)
    mask = near if mask is None else g.op(unreal.MaterialExpressionMax, mask, near)
rim = g.node(unreal.MaterialExpressionFresnel, exponent=2.5, base_reflect_fraction=0.08)
noise_fn = getattr(unreal.NoiseFunction, 'NOISEFUNCTION_GRADIENT_ALU', None)
noise = g.node(unreal.MaterialExpressionNoise, scale=0.02, levels=3, turbulence=True, output_min=0.0, output_max=1.0)
if noise_fn is not None:
    noise.set_editor_property('noise_function', noise_fn)
# 잡음은 위치 입력이 없으면 월드 위치를 쓴다.
# 난류 잡음이 0에 가까운 가는 선을 금으로 쓴다.
crack = g.pow(g.op(unreal.MaterialExpressionOneMinus, noise), 10.0)
skin = g.add(g.add(g.node(unreal.MaterialExpressionConstant, r=0.08), g.mul(rim, k=1.3)), g.mul(crack, k=2.2))
tint = g.lerp(g.vector('Color', RED), g.color(HOT), g.pow(mask, 2.0))
finish(mat, g.mul(g.mul(g.mul(tint, skin), mask), g.scalar('Intensity', 0.0)))
