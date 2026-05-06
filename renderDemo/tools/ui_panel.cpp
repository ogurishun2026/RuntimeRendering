#include "ui_panel.h"

#include <imgui/imgui.h>

#include <GLFW/glfw3.h>

#include <cmath>
#include <cstdint>

namespace {

GLFWwindow* s_window      = nullptr;
int         s_inputChar   = -1;
int         s_scrollAccum = 0;

void charCallback(GLFWwindow*, unsigned int codepoint)
{
    s_inputChar = (int)codepoint;
}

}

void uiPanelInit(GLFWwindow* window)
{
    s_window = window;
    imguiCreate(18.0f);
    glfwSetCharCallback(window, charCallback);
}

void uiPanelShutdown()
{
    imguiDestroy();
}

void uiPanelBeginFrame(GLFWwindow* window, int width, int height, float scrollDelta)
{
    s_scrollAccum += (int)scrollDelta;

    double mx = 0.0, my = 0.0;
    glfwGetCursorPos(window, &mx, &my);

    uint8_t buttons = 0;
    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT)   == GLFW_PRESS) buttons |= IMGUI_MBUT_LEFT;
    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT)  == GLFW_PRESS) buttons |= IMGUI_MBUT_RIGHT;
    if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS) buttons |= IMGUI_MBUT_MIDDLE;

    imguiBeginFrame(
        (int32_t)mx, (int32_t)my,
        buttons, s_scrollAccum,
        (uint16_t)width, (uint16_t)height,
        s_inputChar);

    s_inputChar = -1;
}

static void drawLights(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Lights")) return;
    for (int i = 0; i < 3; ++i)
    {
        ImGui::PushID(i);
        ImGui::Text("Light %d", i);
        ImGui::SliderFloat3("Pos",       &t.lightPos[i][0],   -10.0f, 10.0f);
        ImGui::SliderFloat ("Range",     &t.lightPos[i][3],     0.1f, 50.0f);
        ImGui::ColorEdit3  ("Color",     &t.lightColor[i][0]);
        ImGui::SliderFloat ("Intensity", &t.lightColor[i][3],   0.0f, 10.0f);
        ImGui::Separator();
        ImGui::PopID();
    }
}

static void drawSun(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Sun")) return;
    ImGui::SliderFloat3("Direction",     &t.sunDir[0],   -1.0f, 1.0f);
    ImGui::ColorEdit3  ("Color##sun",    &t.sunColor[0]);
    ImGui::SliderFloat ("Intensity##sun", &t.sunColor[3], 0.0f, 5.0f);
}

static void drawMaterial(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Material (cube/sphere)")) return;
    ImGui::TextDisabled("ambient 全局；spec/shininess 仅对未走 drawLoadedModel 的物体生效");
    ImGui::SliderFloat("Ambient",        &t.matAmbient,       0.0f, 1.0f);
    ImGui::SliderFloat("Spec coef",      &t.matSpecCoef,      0.0f, 1.0f);
    ImGui::SliderFloat("Shininess log2", &t.matShininessLog2, 0.0f, 8.0f);
    ImGui::Text("(shininess = %.0f)", powf(2.0f, t.matShininessLog2));
}

static void drawOutlineCtl(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Outline (post-FX selection)")) return;
    ImGui::Checkbox    ("Enabled##out",      &t.outlineEnabled);
    ImGui::TextDisabled("post-FX mask 边检：alpha 通道当 character mask，环形采样邻居出描边");
    ImGui::SliderFloat ("Width (px)##out",   &t.outlineWidth,      0.5f, 16.0f);
    ImGui::SliderFloat ("Alpha thr##out",    &t.outlineThreshold,  0.0f, 1.0f);
    ImGui::ColorEdit3  ("Color##out",        &t.outlineColor[0]);
    ImGui::SliderFloat ("Opacity##out",      &t.outlineOpacity,    0.0f, 1.0f);
    ImGui::Separator();
    ImGui::Checkbox    ("Pulse##out",        &t.outlinePulse);
    ImGui::SliderFloat ("Pulse speed##out",  &t.outlinePulseSpeed, 0.5f, 10.0f);
}

static void drawBloom(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Bloom / Post Gaussian blur")) return;
    ImGui::Checkbox    ("Enabled##bloom",      &t.bloomEnabled);
    ImGui::SliderFloat ("Threshold##bloom",    &t.bloomThreshold,  0.0f, 2.0f);
    ImGui::SliderFloat ("Intensity##bloom",    &t.bloomIntensity,  0.0f, 3.0f);
    ImGui::SliderInt   ("Iterations##bloom",   &t.bloomBlurIterations, 1, 4);
    ImGui::TextDisabled("每次迭代 sigma *√2 增大；4 次基本能盖住 ~32 px 范围且平滑");
    ImGui::Separator();
    ImGui::Checkbox    ("Bypass threshold (full-screen blur)", &t.bloomBypassThreshold);
    ImGui::TextDisabled("OFF = 选择性 bloom，只亮区发光晕");
    ImGui::TextDisabled("ON  = 整场景进 Gaussian blur，加性混合 = 软焦/朦胧效果");
}

static void drawSkin(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Skin (SSS fake)")) return;
    ImGui::TextDisabled("仅对 Model materials 中 Shading=Skin 的部位生效（默认 Body / Head）");
    ImGui::SliderFloat("Wrap##skin",      &t.skinWrap,         0.0f, 0.6f);
    ImGui::SliderFloat("SSS intensity##skin", &t.skinSssIntensity, 0.0f, 2.0f);
    ImGui::TextDisabled("Wrap 越大终结线越柔；SSS intensity 控制终结线暖红 bleed 强度");
}

static void drawCel(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Cel shading")) return;
    ImGui::Checkbox    ("Enabled##cel",         &t.celEnabled);
    ImGui::TextDisabled("diff/spec 用 smoothstep(thr ± soft, x) 切两段；soft=0 硬边");
    ImGui::SliderFloat ("Diff threshold",       &t.celDiffThreshold, 0.0f, 1.0f);
    ImGui::SliderFloat ("Diff softness",        &t.celDiffSoftness,  0.0f, 0.5f);
    ImGui::Separator();
    ImGui::Checkbox    ("Apply to spec##cel",   &t.celApplyToSpec);
    ImGui::SliderFloat ("Spec threshold",       &t.celSpecThreshold, 0.0f, 1.0f);
    ImGui::SliderFloat ("Spec softness",        &t.celSpecSoftness,  0.0f, 0.5f);
    ImGui::Separator();
    ImGui::SliderFloat ("Diff N smoothing",     &t.diffNormalSmooth, 0.0f, 1.0f);
    ImGui::TextDisabled("0=diffuse 用 normal map（边界凹凸）  1=用顶点法线（光滑）");
    ImGui::TextDisabled("spec 路径不受影响，高光细节保留");
}

static void drawModelMaterials(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Model materials (per-submesh spec)")) return;
    static const char* kShadingItems[] = { "Blinn-Phong (iso)", "Kajiya-Kay (aniso)", "Skin (wrap+SSS)" };
    for (int i = 0; i < Tunables::kModelMatCount; ++i)
    {
        auto& m = t.modelMat[i];
        ImGui::PushID(i);
        ImGui::Text("%d: %s", i, m.name);
        ImGui::SliderFloat("Spec coef##mm",      &m.specCoef,      0.0f, 1.0f);
        ImGui::SliderFloat("Shininess log2##mm", &m.shininessLog2, 0.0f, 8.0f);
        ImGui::Text("(shininess = %.0f)", powf(2.0f, m.shininessLog2));
        ImGui::Combo      ("Shading##mm",        &m.shadingModel, kShadingItems, IM_ARRAYSIZE(kShadingItems));
        ImGui::Separator();
        ImGui::PopID();
    }
}

static void drawModel(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Model")) return;
    ImGui::SliderFloat ("Scale",      &t.modelScale,    0.001f, 0.1f, "%.4f");
    ImGui::SliderFloat3("Position",   &t.modelPos[0],   -10.0f, 10.0f);
    ImGui::Checkbox    ("Spin",       &t.modelSpin);
    ImGui::SliderFloat ("Spin speed", &t.spinSpeed,      0.0f,  5.0f);
}

static void drawCamera(Tunables& t)
{
    if (!ImGui::CollapsingHeader("Camera")) return;
    ImGui::SliderFloat("Orbit sens", &t.orbitSensitivity, 0.001f, 0.02f, "%.4f");
    ImGui::SliderFloat("Pan speed",  &t.panSpeed,         0.5f,  10.0f);
}

void uiPanelDraw(Tunables& t)
{
    ImGui::Begin("Tunables");
    drawLights(t);
    drawSun(t);
    drawMaterial(t);
    drawModelMaterials(t);
    drawOutlineCtl(t);
    drawBloom(t);
    drawSkin(t);
    drawCel(t);
    drawModel(t);
    drawCamera(t);
    ImGui::End();
}

void uiPanelEndFrame()
{
    imguiEndFrame();
}

bool uiPanelWantsMouse()    { return ImGui::GetIO().WantCaptureMouse; }
bool uiPanelWantsKeyboard() { return ImGui::GetIO().WantCaptureKeyboard; }
