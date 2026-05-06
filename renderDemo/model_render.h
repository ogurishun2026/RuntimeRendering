#pragma once

#include <bgfx/bgfx.h>
#include <vector>

struct LoadedModel;

// 一组 per-material 着色参数，按 slotIdx 索引；调用方一般从 Tunables.modelMat[] 拼出来。
// shadingModel: 0 = Blinn-Phong, 1 = Kajiya-Kay aniso。最后塞进 u_material.w 给 fs 走分支。
struct PerMaterialSpec
{
    float specCoef;
    float shininessLog2;
    float shadingModel;
};

// drawLoadedModel 会在每个 submesh 提交前 setUniform(materialUniform,
// {ambient, perSlot[sm.slotIdx].specCoef, perSlot[sm.slotIdx].shininessLog2, 0})，
// 并把 sm.textureId 绑到 stage 0 (s_texColor)、sm.normalTextureId 绑到 stage 1 (s_texNormal)。
// slotIdx 越界或 perSlot==nullptr 时退到中性 fallback (0.15, 5.0)。
// normalTextureId == -1 时绑 fallbackNormalTex（应是 1×1 flat normal）。
void drawLoadedModel(
    bgfx::ViewId                              viewId,
    bgfx::ProgramHandle                       program,
    const LoadedModel&                        model,
    const float                               transform[16],
    bgfx::UniformHandle                       colorSampler,
    bgfx::UniformHandle                       normalSampler,
    bgfx::UniformHandle                       specSampler,
    const std::vector<bgfx::TextureHandle>&   textures,
    bgfx::TextureHandle                       fallbackNormalTex,
    bgfx::TextureHandle                       fallbackSpecTex,   // 1×1 白贴图：spec map 缺失时绑这里
    bgfx::UniformHandle                       materialUniform,
    float                                     ambient,
    const PerMaterialSpec*                    perSlot,
    int                                       slotCount);

// Inverted-hull outline pass：用相同 VB/IB 提交一遍，state 走 CULL_CCW（剔除正面、
// 留背面外壳），shader 端把顶点沿 world-space normal 外扩 u_outline.x 单位，
// fs 出 u_outlineColor.rgb 实色。调用前需 setUniform(u_outline) 和
// setUniform(u_outlineColor)；通常排在 drawLoadedModel 之前以匹配 anime 惯例
// （顺序对正确性不敏感——depth test 自动处理覆盖）。
void drawOutlinePass(
    bgfx::ViewId        viewId,
    bgfx::ProgramHandle program,
    const LoadedModel&  model,
    const float         transform[16]);
