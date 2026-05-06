#include "model_render.h"
#include "mesh_loader.h"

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
    bgfx::TextureHandle                       fallbackSpecTex,
    bgfx::UniformHandle                       materialUniform,
    float                                     ambient,
    const PerMaterialSpec*                    perSlot,
    int                                       slotCount)
{
    // 不设 CULL_*：角色头发/眼睫毛等部分常是双面建模，背面剔除会出现"渐隐/剔除"现象。
    // 性能代价：渲染面数 *2，对当前模型规模可忽略。
    constexpr uint64_t kState = BGFX_STATE_WRITE_RGB
                              | BGFX_STATE_WRITE_A
                              | BGFX_STATE_WRITE_Z
                              | BGFX_STATE_DEPTH_TEST_LESS
                              | BGFX_STATE_MSAA;

    for (const auto& sm : model.submeshes)
    {
        float specCoef     = 0.15f;
        float shinLog2     = 5.0f;
        float shadingModel = 0.0f;  // Blinn-Phong default
        if (perSlot && sm.slotIdx >= 0 && sm.slotIdx < slotCount)
        {
            specCoef     = perSlot[sm.slotIdx].specCoef;
            shinLog2     = perSlot[sm.slotIdx].shininessLog2;
            shadingModel = perSlot[sm.slotIdx].shadingModel;
        }
        const float matVec[4] = { ambient, specCoef, shinLog2, shadingModel };
        bgfx::setUniform(materialUniform, matVec);

        bgfx::TextureHandle nrm = (sm.normalTextureId >= 0
                                   && (size_t)sm.normalTextureId < textures.size())
            ? textures[sm.normalTextureId]
            : fallbackNormalTex;
        bgfx::TextureHandle spc = (sm.specTextureId >= 0
                                   && (size_t)sm.specTextureId < textures.size())
            ? textures[sm.specTextureId]
            : fallbackSpecTex;

        bgfx::setTransform(transform);
        bgfx::setVertexBuffer(0, model.vbh);
        bgfx::setIndexBuffer(sm.ibh);
        bgfx::setTexture(0, colorSampler,  textures[sm.textureId]);
        bgfx::setTexture(1, normalSampler, nrm);
        bgfx::setTexture(2, specSampler,   spc);
        bgfx::setState(kState);
        bgfx::submit(viewId, program);
    }
}

void drawOutlinePass(
    bgfx::ViewId        viewId,
    bgfx::ProgramHandle program,
    const LoadedModel&  model,
    const float         transform[16])
{
    // Inverted hull：剔正留背 → 把"内壳放大版"作为描边。
    // u_outline / u_outlineColor 由调用方在循环外 setUniform 一次即可，
    // 这里只 submit 几何。
    constexpr uint64_t kOutlineState = BGFX_STATE_WRITE_RGB
                                     | BGFX_STATE_WRITE_A
                                     | BGFX_STATE_WRITE_Z
                                     | BGFX_STATE_DEPTH_TEST_LESS
                                     | BGFX_STATE_CULL_CCW
                                     | BGFX_STATE_MSAA;

    for (const auto& sm : model.submeshes)
    {
        bgfx::setTransform(transform);
        bgfx::setVertexBuffer(0, model.vbh);
        bgfx::setIndexBuffer(sm.ibh);
        bgfx::setState(kOutlineState);
        bgfx::submit(viewId, program);
    }
}
