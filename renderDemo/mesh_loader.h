#pragma once

#include <bgfx/bgfx.h>
#include <vector>

struct SubMesh
{
    bgfx::IndexBufferHandle ibh             = BGFX_INVALID_HANDLE;
    int                     textureId       = 0;
    int                     normalTextureId = -1;  // -1 → drawer 退到 flat normal 默认
    int                     specTextureId   = -1;  // -1 → drawer 退到全白（uniform full spec）
    int                     slotIdx         = -1;  // index into per-material spec arrays; -1 = no slot match
};

struct LoadedModel
{
    bgfx::VertexBufferHandle vbh = BGFX_INVALID_HANDLE;
    std::vector<SubMesh>     submeshes;
};

struct MaterialSlot
{
    const char* keyword;
    int         textureIndex;
    int         normalTextureIndex;  // -1 → 没 normal map，drawer 用 flat 默认
    int         specTextureIndex;    // -1 → 没 spec map，drawer 用全白默认
    int         slotIdx;             // 调用方决定语义：通常对应 Tunables.modelMat[] 的下标
};

bool loadObjModel(
    const char*                      objPath,
    const char*                      mtlBaseDir,
    const std::vector<MaterialSlot>& slots,
    int                              fallbackTextureIndex,
    const bgfx::VertexLayout&        layout,
    LoadedModel&                     out);

void destroyLoadedModel(LoadedModel& model);
