#define TINYOBJLOADER_IMPLEMENTATION
#define TINYOBJLOADER_DISABLE_FAST_FLOAT  // fast_float v8.0.2 has constexpr issues under MSVC
#include "tiny_obj_loader.h"

#include "mesh_loader.h"

#include <bgfx/bgfx.h>

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>

namespace {

// Must mirror the field order of PosColorNormalTangentVertex in main.cpp:
// pos(3f) + abgr(u32) + normal(3f) + tangent(4f) + uv(2f).
struct LoaderVertex
{
    float    x, y, z;
    uint32_t abgr;
    float    nx, ny, nz;
    float    tx, ty, tz, tw;  // tangent.xyz + handedness sign
    float    u, v;
};

struct VertexKey
{
    int v, n, t;
    bool operator==(const VertexKey& o) const { return v == o.v && n == o.n && t == o.t; }
};

struct VertexKeyHash
{
    size_t operator()(const VertexKey& k) const noexcept
    {
        size_t h = (size_t)(uint32_t)k.v;
        h = h * 16777619u ^ (size_t)(uint32_t)k.n;
        h = h * 16777619u ^ (size_t)(uint32_t)k.t;
        return h;
    }
};

static std::string normalizeMaterialName(const std::string& raw)
{
    std::string s = raw;
    if (s.compare(0, 5, "Tifa_") == 0) s = s.substr(5);

    size_t pos = s.size();
    while (pos > 0 && std::isdigit((unsigned char)s[pos - 1])) --pos;
    if (pos >= 2 && s[pos - 2] == 'S' && s[pos - 1] == 'G')
    {
        s = s.substr(0, pos - 2);
    }

    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static const MaterialSlot* resolveSlot(
    const std::string&               materialName,
    const std::vector<MaterialSlot>& slots)
{
    std::string norm = normalizeMaterialName(materialName);
    for (const auto& s : slots)
    {
        if (norm.find(s.keyword) != std::string::npos)
            return &s;
    }
    return nullptr;
}

}

bool loadObjModel(
    const char*                      objPath,
    const char*                      mtlBaseDir,
    const std::vector<MaterialSlot>& slots,
    int                              fallbackTextureIndex,
    const bgfx::VertexLayout&        layout,
    LoadedModel&                     out)
{
    if ((bgfx::getCaps()->supported & BGFX_CAPS_INDEX32) == 0)
    {
        fprintf(stderr, "[mesh_loader] Renderer does not support INDEX32; cannot load %s\n", objPath);
        return false;
    }

    tinyobj::attrib_t                 attrib;
    std::vector<tinyobj::shape_t>     shapes;
    std::vector<tinyobj::material_t>  materials;
    std::string                       warn, err;

    bool ok = tinyobj::LoadObj(&attrib, &shapes, &materials, &warn, &err,
                                objPath, mtlBaseDir, /*triangulate=*/true);
    if (!warn.empty()) fprintf(stderr, "[mesh_loader] WARN: %s\n", warn.c_str());
    if (!err.empty())  fprintf(stderr, "[mesh_loader] ERR:  %s\n", err.c_str());
    if (!ok)
    {
        fprintf(stderr, "[mesh_loader] LoadObj failed: %s\n", objPath);
        return false;
    }

    const bool hasNormals   = !attrib.normals.empty();
    const bool hasTexCoords = !attrib.texcoords.empty();

    std::unordered_map<int, std::vector<uint32_t>> buckets;

    std::unordered_map<VertexKey, uint32_t, VertexKeyHash> dedup;
    std::vector<LoaderVertex> verts;
    verts.reserve(attrib.vertices.size() / 3);

    size_t rawCount = 0;
    for (const auto& shape : shapes)
    {
        const auto& mesh = shape.mesh;
        size_t indexOffset = 0;
        for (size_t f = 0; f < mesh.num_face_vertices.size(); ++f)
        {
            int faceVerts = mesh.num_face_vertices[f];
            int matId     = (f < mesh.material_ids.size()) ? mesh.material_ids[f] : -1;

            float fnx = 0.0f, fny = 1.0f, fnz = 0.0f;
            if (!hasNormals && faceVerts >= 3)
            {
                const auto& i0 = mesh.indices[indexOffset + 0];
                const auto& i1 = mesh.indices[indexOffset + 1];
                const auto& i2 = mesh.indices[indexOffset + 2];
                float p0[3] = { attrib.vertices[3*i0.vertex_index+0],
                                attrib.vertices[3*i0.vertex_index+1],
                                attrib.vertices[3*i0.vertex_index+2] };
                float p1[3] = { attrib.vertices[3*i1.vertex_index+0],
                                attrib.vertices[3*i1.vertex_index+1],
                                attrib.vertices[3*i1.vertex_index+2] };
                float p2[3] = { attrib.vertices[3*i2.vertex_index+0],
                                attrib.vertices[3*i2.vertex_index+1],
                                attrib.vertices[3*i2.vertex_index+2] };
                float ax = p1[0]-p0[0], ay = p1[1]-p0[1], az = p1[2]-p0[2];
                float bx = p2[0]-p0[0], by = p2[1]-p0[1], bz = p2[2]-p0[2];
                fnx = ay*bz - az*by;
                fny = az*bx - ax*bz;
                fnz = ax*by - ay*bx;
                float len = sqrtf(fnx*fnx + fny*fny + fnz*fnz);
                if (len > 1e-6f) { fnx/=len; fny/=len; fnz/=len; }
            }

            for (int v = 0; v < faceVerts; ++v)
            {
                const auto& idx = mesh.indices[indexOffset + v];
                ++rawCount;

                VertexKey key{ idx.vertex_index, idx.normal_index, idx.texcoord_index };
                auto it = dedup.find(key);
                uint32_t newIdx;
                if (it != dedup.end())
                {
                    newIdx = it->second;
                }
                else
                {
                    LoaderVertex lv{};
                    lv.x = attrib.vertices[3 * idx.vertex_index + 0];
                    lv.y = attrib.vertices[3 * idx.vertex_index + 1];
                    lv.z = attrib.vertices[3 * idx.vertex_index + 2];
                    lv.abgr = 0xffffffffu;
                    if (hasNormals && idx.normal_index >= 0)
                    {
                        lv.nx = attrib.normals[3 * idx.normal_index + 0];
                        lv.ny = attrib.normals[3 * idx.normal_index + 1];
                        lv.nz = attrib.normals[3 * idx.normal_index + 2];
                    }
                    else
                    {
                        lv.nx = fnx; lv.ny = fny; lv.nz = fnz;
                    }
                    if (hasTexCoords && idx.texcoord_index >= 0)
                    {
                        lv.u = attrib.texcoords[2 * idx.texcoord_index + 0];
                        lv.v = 1.0f - attrib.texcoords[2 * idx.texcoord_index + 1];
                    }
                    else
                    {
                        lv.u = 0.0f; lv.v = 0.0f;
                    }
                    newIdx = (uint32_t)verts.size();
                    verts.push_back(lv);
                    dedup.emplace(key, newIdx);
                }
                buckets[matId].push_back(newIdx);
            }
            indexOffset += faceVerts;
        }
    }

    if (verts.empty() || buckets.empty())
    {
        fprintf(stderr, "[mesh_loader] %s: no geometry\n", objPath);
        return false;
    }

    // ---- Tangent pass (B2) ----------------------------------------------
    // Pass A: 累加每条边贡献到顶点（per-face tangent/bitangent 推导自 UV gradient）。
    // Pass B: 每顶点 Gram-Schmidt 正交化 + 算 handedness sign，写入 LoaderVertex。
    // 没 UV 时全填占位 (1,0,0,1)，cube/sphere 路径同款。
    {
        struct Vec3 { float x, y, z; };
        std::vector<Vec3> tAccum(verts.size(), Vec3{0.0f, 0.0f, 0.0f});
        std::vector<Vec3> bAccum(verts.size(), Vec3{0.0f, 0.0f, 0.0f});

        if (hasTexCoords)
        {
            for (auto& kv : buckets)
            {
                const auto& idxList = kv.second;
                for (size_t i = 0; i + 2 < idxList.size(); i += 3)
                {
                    uint32_t i0 = idxList[i + 0];
                    uint32_t i1 = idxList[i + 1];
                    uint32_t i2 = idxList[i + 2];
                    const LoaderVertex& v0 = verts[i0];
                    const LoaderVertex& v1 = verts[i1];
                    const LoaderVertex& v2 = verts[i2];

                    float e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
                    float e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
                    float du1 = v1.u - v0.u, dv1 = v1.v - v0.v;
                    float du2 = v2.u - v0.u, dv2 = v2.v - v0.v;

                    float denom = du1 * dv2 - du2 * dv1;
                    if (fabsf(denom) < 1e-8f) continue;
                    float inv = 1.0f / denom;

                    float tx = (e1x * dv2 - e2x * dv1) * inv;
                    float ty = (e1y * dv2 - e2y * dv1) * inv;
                    float tz = (e1z * dv2 - e2z * dv1) * inv;
                    float bxv = (e2x * du1 - e1x * du2) * inv;
                    float byv = (e2y * du1 - e1y * du2) * inv;
                    float bzv = (e2z * du1 - e1z * du2) * inv;

                    uint32_t triIdx[3] = { i0, i1, i2 };
                    for (uint32_t idx : triIdx)
                    {
                        tAccum[idx].x += tx;  tAccum[idx].y += ty;  tAccum[idx].z += tz;
                        bAccum[idx].x += bxv; bAccum[idx].y += byv; bAccum[idx].z += bzv;
                    }
                }
            }
        }

        size_t fallbackCount = 0;
        for (size_t vi = 0; vi < verts.size(); ++vi)
        {
            LoaderVertex& v = verts[vi];

            if (!hasTexCoords)
            {
                v.tx = 1.0f; v.ty = 0.0f; v.tz = 0.0f; v.tw = 1.0f;
                continue;
            }

            float nx = v.nx, ny = v.ny, nz = v.nz;
            float tx = tAccum[vi].x, ty = tAccum[vi].y, tz = tAccum[vi].z;

            // Gram-Schmidt：T -= N * (N·T)
            float ndott = nx * tx + ny * ty + nz * tz;
            tx -= nx * ndott;
            ty -= ny * ndott;
            tz -= nz * ndott;

            float tlen = sqrtf(tx * tx + ty * ty + tz * tz);
            if (tlen > 1e-6f)
            {
                float inv = 1.0f / tlen;
                tx *= inv; ty *= inv; tz *= inv;
            }
            else
            {
                // 退化（孤立顶点 / UV 全相同）。挑跟 N 最不平行的轴叉乘出一个 T。
                float ax = 1.0f, ay = 0.0f, az = 0.0f;
                if (fabsf(nx) > fabsf(ny) && fabsf(nx) > fabsf(nz)) { ax = 0.0f; ay = 1.0f; az = 0.0f; }
                tx = ny * az - nz * ay;
                ty = nz * ax - nx * az;
                tz = nx * ay - ny * ax;
                float l = sqrtf(tx * tx + ty * ty + tz * tz);
                if (l > 1e-6f) { tx /= l; ty /= l; tz /= l; }
                else           { tx = 1.0f; ty = 0.0f; tz = 0.0f; }
                ++fallbackCount;
            }

            // handedness sign = sign(dot(B_accum, cross(N, T)))
            float ntx = ny * tz - nz * ty;
            float nty = nz * tx - nx * tz;
            float ntz = nx * ty - ny * tx;
            float dotBxNxT = bAccum[vi].x * ntx + bAccum[vi].y * nty + bAccum[vi].z * ntz;
            float sign = (dotBxNxT >= 0.0f) ? 1.0f : -1.0f;

            v.tx = tx; v.ty = ty; v.tz = tz; v.tw = sign;
        }

        if (fallbackCount > 0)
        {
            printf("[mesh_loader] tangent fallback used on %llu / %llu verts\n",
                   (unsigned long long)fallbackCount, (unsigned long long)verts.size());
        }
    }

    out.vbh = bgfx::createVertexBuffer(
        bgfx::copy(verts.data(), (uint32_t)(verts.size() * sizeof(LoaderVertex))),
        layout);

    for (auto& kv : buckets)
    {
        int matId = kv.first;
        std::vector<uint32_t>& idxList = kv.second;

        std::string matName = (matId >= 0 && matId < (int)materials.size())
            ? materials[matId].name
            : std::string("<no material>");
        const MaterialSlot* slot = (matId >= 0 && matId < (int)materials.size())
            ? resolveSlot(matName, slots)
            : nullptr;
        int texId    = slot ? slot->textureIndex       : fallbackTextureIndex;
        int normalId = slot ? slot->normalTextureIndex : -1;
        int specId   = slot ? slot->specTextureIndex   : -1;
        int slotIdx  = slot ? slot->slotIdx            : -1;

        SubMesh sm;
        sm.ibh = bgfx::createIndexBuffer(
            bgfx::copy(idxList.data(), (uint32_t)(idxList.size() * sizeof(uint32_t))),
            BGFX_BUFFER_INDEX32);
        sm.textureId       = texId;
        sm.normalTextureId = normalId;
        sm.specTextureId   = specId;
        sm.slotIdx         = slotIdx;
        out.submeshes.push_back(sm);

        printf("[mesh_loader]   material '%s' -> texId %d, normId %d, specId %d, slotIdx %d (%llu indices)\n",
               matName.c_str(), texId, normalId, specId, slotIdx, (unsigned long long)idxList.size());
    }

    printf("[mesh_loader] %s: raw verts %llu, dedup verts %llu, submeshes %llu\n",
           objPath,
           (unsigned long long)rawCount,
           (unsigned long long)verts.size(),
           (unsigned long long)out.submeshes.size());
    fflush(stdout);

    return true;
}

void destroyLoadedModel(LoadedModel& model)
{
    for (auto& sm : model.submeshes)
    {
        if (bgfx::isValid(sm.ibh)) bgfx::destroy(sm.ibh);
    }
    model.submeshes.clear();
    if (bgfx::isValid(model.vbh)) bgfx::destroy(model.vbh);
    model.vbh = BGFX_INVALID_HANDLE;
}
