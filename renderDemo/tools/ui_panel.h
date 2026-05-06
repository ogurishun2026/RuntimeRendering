#pragma once

struct GLFWwindow;

struct Tunables
{
    // 3 RGB 点光：xyz=position, w=range / rgb=color, a=intensity
    float lightPos[3][4]   = {
        { 5.0f,  2.0f,  0.0f, 10.0f},
        {-2.5f,  2.0f,  4.3f, 10.0f},
        {-2.5f,  2.0f, -4.3f, 10.0f},
    };
    float lightColor[3][4] = {
        {1.0f, 0.2f, 0.2f, 1.5f},
        {0.2f, 1.0f, 0.2f, 1.5f},
        {0.2f, 0.2f, 1.0f, 1.5f},
    };

    // 太阳方向光：xyz=指向光源, w=padding / rgb=color, a=intensity
    float sunDir[4]   = {0.5f, 1.0f, 0.4f, 0.0f};
    float sunColor[4] = {1.0f, 1.0f, 1.0f, 0.8f};

    // 相机
    float orbitSensitivity = 0.005f;
    float panSpeed         = 3.0f;

    // Model（当前加载 Sakura；同尺度量级与 Tifa 接近，沿用旧默认值）
    float modelScale  = 0.012f;
    float modelPos[3] = {0.0f, -1.0f, -3.0f};
    bool  modelSpin   = true;
    float spinSpeed   = 1.0f;

    // 材质 uniform 三件套（u_material.x=ambient, .y=specCoef, .z=log2(shininess)）
    // ambient 全局（所有几何共用）；specCoef/shininessLog2 仅对 cube/sphere 这类未走
    // drawLoadedModel 的 instance 生效。Sakura 等加载模型走 modelMat[] 的 per-submesh 值。
    float matAmbient       = 0.1f;
    float matSpecCoef      = 0.15f;
    float matShininessLog2 = 5.0f;  // exp2(5) = 32

    // 卡通 / cel-shading 开关与参数。原理：把 halfLambert / Blinn-Phong 的连续值
    // 用 smoothstep(thr - soft, thr + soft, x) 卡成两段——阈值以下=阴影、以上=光，
    // 中间过渡带由 softness 控制（0 → 硬边纯二次元，0.2+ → 接近原始平滑光照）。
    // diff/spec 各自独立阈值与软度；spec 段还多一个总开关方便对比。
    // Selection-style outline (post-FX, mask-based)
    // fs_post 采 offscreen color.alpha 当 character mask（character=1, bg=0），
    // 在背景像素上环形采邻居 alpha → 邻居有 character 就在背景一侧绘 outline 色。
    // 跟 Dota/Diablo 选中描边同款；干净（无 inverted-hull 的 thin geometry 副作用），
    // 但不画在角色身上，只画在角色周围一圈。
    bool  outlineEnabled     = true;
    float outlineWidth       = 2.0f;   // pixels；1=细线，3-5=明显光晕，8+=粗 halo
    float outlineThreshold   = 0.5f;   // alpha 判定阈值
    float outlineColor[3]    = {0.0f, 0.0f, 0.0f};
    float outlineOpacity     = 1.0f;
    bool  outlinePulse       = false;
    float outlinePulseSpeed  = 2.0f;   // rad/sec，2.0 ≈ 0.32 Hz

    // Bloom 后处理（B-3..B-7 分阶段做）
    // B-3 完成只是 bright extract 写到 bright FBO；composite 在 B-6 之后才能看到效果
    // intensity 留到 B-7 加；B-3..B-5 知道 enabled + threshold 就够
    bool  bloomEnabled         = true;
    float bloomThreshold       = 0.3f;  // luminance 阈值，超过这个值的像素进入 bloom 通道
    float bloomIntensity       = 1.2f;  // composite 时 blurred bright 的乘子
    int   bloomBlurIterations  = 3;     // H+V blur ping-pong 次数 (1..4)。每次迭代 sigma *√2，多次小半径 blur 比单次大半径平滑
    bool  bloomBypassThreshold = false; // ON = 整场景过 Gaussian blur post（高斯模糊/软焦效果）；OFF = 选择性 bloom

    bool  celEnabled         = false;
    float celDiffThreshold   = 0.5f;
    float celDiffSoftness    = 0.05f;
    bool  celApplyToSpec     = true;
    float celSpecThreshold   = 0.4f;
    float celSpecSoftness    = 0.02f;
    // 0 = diffuse 用 perturbed N（normal map 全开），1 = 用顶点法线（边界平滑、皮肤柔化）。
    // spec 路径始终用 perturbed N，所以高光细节不丢。在 cel 模式下尤其有用，
    // 写实模式下抬高也能减弱皮肤上的 normal map 噪声。
    float diffNormalSmooth   = 0.0f;

    // B1.5 per-material specular —— Sakura 6 个材质各一组。
    // 索引顺序须与 main.cpp 的 sakuraSlots 保持一致：0=Body, 1=Eye, 2=Eyelash, 3=Hair, 4=Head, 5=Other。
    struct ModelMatSpec
    {
        const char* name;
        float       specCoef;       // 0..1
        float       shininessLog2;  // 0..8 → exp2 还原 shininess 指数
        int         shadingModel;   // 0 = Blinn-Phong (isotropic), 1 = Kajiya-Kay aniso（头发用）
    };
    static constexpr int kModelMatCount = 6;
    // shadingModel: 0 = Blinn-Phong + half-Lambert²，1 = Kajiya-Kay aniso（spec 沿 tangent 拉条），
    //               2 = Skin (wrap diffuse + terminator warm tint，廉价 SSS 近似)
    ModelMatSpec modelMat[kModelMatCount] = {
        {"Body",    0.05f, 5.0f, 2},  // 身体皮肤：wrap+SSS
        {"Eye",     0.30f, 7.0f, 0},  // 眼角膜：亮且锐
        {"Eyelash", 0.02f, 4.0f, 0},  // 睫毛：基本 matte
        {"Hair",    0.10f, 6.0f, 1},  // 头发：Kajiya-Kay 沿 tangent 拉条高光
        {"Head",    0.05f, 5.0f, 2},  // 面部皮肤：wrap+SSS
        {"Other",   0.03f, 4.0f, 0},  // 杂项：裙子/腰带/配饰，整体偏 matte
    };

    // 皮肤参数（仅对 shadingModel == 2 的 submesh 生效）
    float skinWrap          = 0.4f;  // wrap diffuse 偏移：(NL + wrap) / (1 + wrap)，0=Lambert / 0.6=很软
    float skinSssIntensity  = 0.6f;  // 终结线暖色 bleed 强度（warm color 暂硬编 vec3(1.0, 0.4, 0.3)）
};

void uiPanelInit(GLFWwindow* window);
void uiPanelShutdown();

// 主循环顺序：Input::newFrame() → uiPanelBeginFrame → uiPanelDraw(t) → 渲染 → tools::perfOverlay() → uiPanelEndFrame → bgfx::frame
void uiPanelBeginFrame(GLFWwindow* window, int width, int height, float scrollDelta);
void uiPanelDraw(Tunables& t);
void uiPanelEndFrame();

bool uiPanelWantsMouse();
bool uiPanelWantsKeyboard();
