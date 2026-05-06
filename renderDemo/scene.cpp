#include "scene.h"

#include <bx/math.h>

namespace
{
    void buildModelMatrix(float* out, const ShapeInstance& s)
    {
        float scale[16], rot[16], trans[16], sr[16];
        bx::mtxScale(scale, s.scale, s.scale, s.scale);
        bx::mtxRotateXYZ(rot,
            s.rotation[0], s.rotation[1], s.rotation[2]);
        bx::mtxTranslate(trans,
            s.position[0], s.position[1], s.position[2]);

        bx::mtxMul(sr,  scale, rot);
        bx::mtxMul(out, sr,    trans);
    }
}

void Scene::addCube(float x, float y, float z, float scale, int textureId)
{
    ShapeInstance s;
    s.meshId      = kMeshCube;
    s.textureId   = textureId;
    s.position[0] = x; s.position[1] = y; s.position[2] = z;
    s.scale       = scale;
    m_instances.push_back(s);
}

void Scene::addSphere(float x, float y, float z, float scale, int textureId)
{
    ShapeInstance s;
    s.meshId      = kMeshSphere;
    s.textureId   = textureId;
    s.position[0] = x; s.position[1] = y; s.position[2] = z;
    s.scale       = scale;
    m_instances.push_back(s);
}

void Scene::addShape(const ShapeInstance& inst)
{
    m_instances.push_back(inst);
}

void Scene::drawAll(bgfx::ViewId                            viewId,
                    bgfx::ProgramHandle                     program,
                    const std::vector<Mesh>&                meshes,
                    const std::vector<bgfx::TextureHandle>& textures,
                    bgfx::UniformHandle                     samplerUniform) const
{
    constexpr uint64_t kState =
        BGFX_STATE_WRITE_RGB
        | BGFX_STATE_WRITE_A
        | BGFX_STATE_WRITE_Z
        | BGFX_STATE_DEPTH_TEST_LESS
        | BGFX_STATE_CULL_CW;

    for (const auto& inst : m_instances)
    {
        if (inst.meshId < 0 || (size_t)inst.meshId >= meshes.size())
            continue;
        if (inst.textureId < 0 || (size_t)inst.textureId >= textures.size())
            continue;

        const Mesh&               mesh = meshes[inst.meshId];
        const bgfx::TextureHandle tex  = textures[inst.textureId];

        float model[16];
        buildModelMatrix(model, inst);

        bgfx::setTransform(model);
        bgfx::setVertexBuffer(0, mesh.vbh);
        bgfx::setIndexBuffer(mesh.ibh);
        bgfx::setTexture(0, samplerUniform, tex);
        bgfx::setState(kState);
        bgfx::submit(viewId, program);
    }
}
