#pragma once

#include <bgfx/bgfx.h>
#include <vector>

struct Mesh
{
    bgfx::VertexBufferHandle vbh = BGFX_INVALID_HANDLE;
    bgfx::IndexBufferHandle  ibh = BGFX_INVALID_HANDLE;
};

struct ShapeInstance
{
    int   meshId      = 0;
    int   textureId   = 0;
    float position[3] = { 0.0f, 0.0f, 0.0f };
    float rotation[3] = { 0.0f, 0.0f, 0.0f };
    float scale       = 1.0f;
};

class Scene
{
public:
    void addCube  (float x, float y, float z, float scale = 1.0f, int textureId = 0);
    void addSphere(float x, float y, float z, float scale = 1.0f, int textureId = 0);
    void addShape (const ShapeInstance& inst);

    void drawAll(bgfx::ViewId                            viewId,
                 bgfx::ProgramHandle                     program,
                 const std::vector<Mesh>&                meshes,
                 const std::vector<bgfx::TextureHandle>& textures,
                 bgfx::UniformHandle                     samplerUniform) const;

    std::vector<ShapeInstance>&       instances()       { return m_instances; }
    const std::vector<ShapeInstance>& instances() const { return m_instances; }

    static constexpr int kMeshCube   = 0;
    static constexpr int kMeshSphere = 1;

private:
    std::vector<ShapeInstance> m_instances;
};
