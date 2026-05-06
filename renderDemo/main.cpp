#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include <GLFW/glfw3.h>

#define NOMINMAX
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#define BX_PLATFORM_WINDOWS 1

#include <bx/bx.h>
#include <bx/math.h>
#include <bx/timer.h>
#include <bx/allocator.h>
#include <bimg/decode.h>

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>

#include "camera.h"
#include "input.h"
#include "scene.h"
#include "tools/perf_overlay.h"
#include "mesh_loader.h"
#include "model_render.h"
#include "tools/ui_panel.h"

#include <imgui/imgui.h>

static int s_width = 1280;
static int s_height = 720;
static bool s_exit = false;

// ---- Post pipeline FBO 状态 -------------------------------------------------
// 主 offscreen：跟 backbuffer 同分辨率，scene 渲到这里。color + depth 都可采样
// （depth 留给以后 depth-edge / DOF 用）。无 MSAA（resolve 复杂；后续如发现锯齿再补）。
//
// Bright FBO（B-3）：半分辨率 RGBA8，bloom bright extract 输出目标。半分辨率是 bloom
// 标配——blur 需要的填充率 *4 的省，且高斯本来就是低频用得着。
static bgfx::FrameBufferHandle s_offscreenFB    = BGFX_INVALID_HANDLE;
static bgfx::TextureHandle     s_offscreenColor = BGFX_INVALID_HANDLE;
static bgfx::TextureHandle     s_offscreenDepth = BGFX_INVALID_HANDLE;
static bgfx::FrameBufferHandle s_brightFB       = BGFX_INVALID_HANDLE;
static bgfx::TextureHandle     s_brightColor    = BGFX_INVALID_HANDLE;
static bgfx::FrameBufferHandle s_pingFB         = BGFX_INVALID_HANDLE;
static bgfx::TextureHandle     s_pingColor      = BGFX_INVALID_HANDLE;
static bgfx::FrameBufferHandle s_pongFB         = BGFX_INVALID_HANDLE;
static bgfx::TextureHandle     s_pongColor      = BGFX_INVALID_HANDLE;
static uint32_t                s_brightW        = 0;
static uint32_t                s_brightH        = 0;

static void destroyOffscreenFB()
{
    if (bgfx::isValid(s_pongFB))         bgfx::destroy(s_pongFB);
    if (bgfx::isValid(s_pongColor))      bgfx::destroy(s_pongColor);
    if (bgfx::isValid(s_pingFB))         bgfx::destroy(s_pingFB);
    if (bgfx::isValid(s_pingColor))      bgfx::destroy(s_pingColor);
    if (bgfx::isValid(s_brightFB))       bgfx::destroy(s_brightFB);
    if (bgfx::isValid(s_brightColor))    bgfx::destroy(s_brightColor);
    if (bgfx::isValid(s_offscreenFB))    bgfx::destroy(s_offscreenFB);
    if (bgfx::isValid(s_offscreenColor)) bgfx::destroy(s_offscreenColor);
    if (bgfx::isValid(s_offscreenDepth)) bgfx::destroy(s_offscreenDepth);
    s_pongFB         = BGFX_INVALID_HANDLE;
    s_pongColor      = BGFX_INVALID_HANDLE;
    s_pingFB         = BGFX_INVALID_HANDLE;
    s_pingColor      = BGFX_INVALID_HANDLE;
    s_brightFB       = BGFX_INVALID_HANDLE;
    s_brightColor    = BGFX_INVALID_HANDLE;
    s_offscreenFB    = BGFX_INVALID_HANDLE;
    s_offscreenColor = BGFX_INVALID_HANDLE;
    s_offscreenDepth = BGFX_INVALID_HANDLE;
}

static void createOffscreenFB(uint32_t w, uint32_t h)
{
    const uint64_t sampleFlagsPoint =
          BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT
        | BGFX_SAMPLER_U_CLAMP   | BGFX_SAMPLER_V_CLAMP;
    // bright FBO 用 bilinear 让 B-6 composite 上采样时自然平滑
    const uint64_t sampleFlagsLinear =
          BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;

    // 主 offscreen
    s_offscreenColor = bgfx::createTexture2D(
        (uint16_t)w, (uint16_t)h, false, 1,
        bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_RT | sampleFlagsPoint);
    bgfx::setName(s_offscreenColor, "OffscreenColor");

    s_offscreenDepth = bgfx::createTexture2D(
        (uint16_t)w, (uint16_t)h, false, 1,
        bgfx::TextureFormat::D24S8,
        BGFX_TEXTURE_RT | sampleFlagsPoint);
    bgfx::setName(s_offscreenDepth, "OffscreenDepth");

    bgfx::TextureHandle handles[2] = { s_offscreenColor, s_offscreenDepth };
    s_offscreenFB = bgfx::createFrameBuffer(2, handles, false);
    bgfx::setName(s_offscreenFB, "OffscreenFB");

    // Bloom 半分辨率三连：bright (B-3 输出) → ping (B-4 横向 blur) → pong (B-5 纵向 blur)
    s_brightW = w > 1 ? (w / 2) : 1;
    s_brightH = h > 1 ? (h / 2) : 1;

    s_brightColor = bgfx::createTexture2D(
        (uint16_t)s_brightW, (uint16_t)s_brightH, false, 1,
        bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_RT | sampleFlagsLinear);
    bgfx::setName(s_brightColor, "BrightColor");
    s_brightFB = bgfx::createFrameBuffer(1, &s_brightColor, false);
    bgfx::setName(s_brightFB, "BrightFB");

    s_pingColor = bgfx::createTexture2D(
        (uint16_t)s_brightW, (uint16_t)s_brightH, false, 1,
        bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_RT | sampleFlagsLinear);
    bgfx::setName(s_pingColor, "BloomPingColor");
    s_pingFB = bgfx::createFrameBuffer(1, &s_pingColor, false);
    bgfx::setName(s_pingFB, "BloomPingFB");

    s_pongColor = bgfx::createTexture2D(
        (uint16_t)s_brightW, (uint16_t)s_brightH, false, 1,
        bgfx::TextureFormat::RGBA8,
        BGFX_TEXTURE_RT | sampleFlagsLinear);
    bgfx::setName(s_pongColor, "BloomPongColor");
    s_pongFB = bgfx::createFrameBuffer(1, &s_pongColor, false);
    bgfx::setName(s_pongFB, "BloomPongFB");
}

static void glfw_error_callback(int error, const char* description)
{
    fprintf(stderr, "GLFW Error %d: %s\n", error, description);
}

static void glfw_key_callback(GLFWwindow* window, int key, int scancode, int action, int mods)
{
    if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard) return;
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
    {
        s_exit = true;
    }
}

static void glfw_framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    s_width = width;
    s_height = height;
    bgfx::reset(width, height, BGFX_RESET_VSYNC | BGFX_RESET_MSAA_X4);
    // offscreen FBO 也得跟着 resize（贴 backbuffer 同分辨率）
    destroyOffscreenFB();
    createOffscreenFB((uint32_t)width, (uint32_t)height);
}

struct PosColorNormalTangentVertex
{
    float    m_x, m_y, m_z;
    uint32_t m_abgr;
    float    m_nx, m_ny, m_nz;
    float    m_tx, m_ty, m_tz, m_tw;  // tangent.xyz + handedness sign (.w in {-1, +1})
    float    m_u, m_v;

    static void init()
    {
        ms_layout.begin()
            .add(bgfx::Attrib::Position,  3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Color0,    4, bgfx::AttribType::Uint8, true)
            .add(bgfx::Attrib::Normal,    3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Tangent,   4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .end();
    }
    static bgfx::VertexLayout ms_layout;
};

bgfx::VertexLayout PosColorNormalTangentVertex::ms_layout;

// 24 vertices: each face has 4 verts with its own face normal and uv mapped
// so the full albedo texture covers the face once. Tangent 占位 (1,0,0,1) ——
// cube/sphere 当前不渲染（scene.addCube 等已注释），如果将来重启用且要 normal map
// 正确作用，需要按面给每条 tangent 重算。
static PosColorNormalTangentVertex s_cubeVertices[] =
{
    // -Z face, normal (0,0,-1)
    {-1.0f, -1.0f, -1.0f, 0xff000000,  0.0f,  0.0f, -1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f},
    { 1.0f, -1.0f, -1.0f, 0xff0000ff,  0.0f,  0.0f, -1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f},
    { 1.0f,  1.0f, -1.0f, 0xff00ffff,  0.0f,  0.0f, -1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f},
    {-1.0f,  1.0f, -1.0f, 0xff00ff00,  0.0f,  0.0f, -1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 1.0f},

    // +Z face, normal (0,0,+1)
    {-1.0f, -1.0f,  1.0f, 0xffff0000,  0.0f,  0.0f,  1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f},
    { 1.0f, -1.0f,  1.0f, 0xffff00ff,  0.0f,  0.0f,  1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f},
    { 1.0f,  1.0f,  1.0f, 0xffffffff,  0.0f,  0.0f,  1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f},
    {-1.0f,  1.0f,  1.0f, 0xffffff00,  0.0f,  0.0f,  1.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 1.0f},

    // -X face, normal (-1,0,0)
    {-1.0f, -1.0f, -1.0f, 0xff000000, -1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f},
    {-1.0f,  1.0f, -1.0f, 0xff00ff00, -1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 1.0f},
    {-1.0f, -1.0f,  1.0f, 0xffff0000, -1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f},
    {-1.0f,  1.0f,  1.0f, 0xffffff00, -1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f},

    // +X face, normal (+1,0,0)
    { 1.0f, -1.0f, -1.0f, 0xff0000ff,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f},
    { 1.0f,  1.0f, -1.0f, 0xff00ffff,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 1.0f},
    { 1.0f, -1.0f,  1.0f, 0xffff00ff,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f},
    { 1.0f,  1.0f,  1.0f, 0xffffffff,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f},

    // -Y face, normal (0,-1,0)
    {-1.0f, -1.0f, -1.0f, 0xff000000,  0.0f, -1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f},
    { 1.0f, -1.0f, -1.0f, 0xff0000ff,  0.0f, -1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f},
    {-1.0f, -1.0f,  1.0f, 0xffff0000,  0.0f, -1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 1.0f},
    { 1.0f, -1.0f,  1.0f, 0xffff00ff,  0.0f, -1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f},

    // +Y face, normal (0,+1,0)
    { 1.0f,  1.0f, -1.0f, 0xff00ffff,  0.0f,  1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 0.0f},
    {-1.0f,  1.0f, -1.0f, 0xff00ff00,  0.0f,  1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 0.0f},
    { 1.0f,  1.0f,  1.0f, 0xffffffff,  0.0f,  1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  1.0f, 1.0f},
    {-1.0f,  1.0f,  1.0f, 0xffffff00,  0.0f,  1.0f,  0.0f,  1.0f, 0.0f, 0.0f, 1.0f,  0.0f, 1.0f},
};

static const uint16_t s_cubeTriList[] =
{
     0,  1,  2,    0,  2,  3,
     4,  6,  5,    4,  7,  6,
    10,  8,  9,   10,  9, 11,
    12, 14, 15,   12, 15, 13,
    18, 19, 17,   18, 17, 16,
    21, 20, 22,   21, 22, 23,
};

static void generateUVSphere(uint32_t stacks, uint32_t slices,
                             std::vector<PosColorNormalTangentVertex>& outVerts,
                             std::vector<uint16_t>& outIdx)
{
    outVerts.clear();
    outIdx.clear();
    outVerts.reserve((stacks + 1) * (slices + 1));
    outIdx.reserve(stacks * slices * 6);

    const float kPi  = 3.14159265358979323846f;
    const float kPi2 = kPi * 2.0f;

    for (uint32_t i = 0; i <= stacks; ++i)
    {
        float v   = (float)i / (float)stacks;
        float phi = v * kPi;
        float sp  = sinf(phi);
        float cp  = cosf(phi);

        for (uint32_t j = 0; j <= slices; ++j)
        {
            float u     = (float)j / (float)slices;
            float theta = u * kPi2;
            float st    = sinf(theta);
            float ct    = cosf(theta);

            float x = sp * ct;
            float y = cp;
            float z = sp * st;

            uint32_t r  = (uint32_t)((x * 0.5f + 0.5f) * 255.0f);
            uint32_t g  = (uint32_t)((y * 0.5f + 0.5f) * 255.0f);
            uint32_t bb = (uint32_t)((z * 0.5f + 0.5f) * 255.0f);
            uint32_t abgr = (0xffu << 24) | (bb << 16) | (g << 8) | r;

            // v=0 at top (i=0, y=+1), v=1 at bottom (i=stacks, y=-1)
            // 球面上经度方向的切线 = (-sin(theta), 0, cos(theta))；handedness +1
            float tx = -st, ty = 0.0f, tz = ct;
            PosColorNormalTangentVertex vert = { x, y, z, abgr, x, y, z, tx, ty, tz, 1.0f, u, v };
            outVerts.push_back(vert);
        }
    }

    uint32_t cols = slices + 1;
    for (uint32_t i = 0; i < stacks; ++i)
    {
        for (uint32_t j = 0; j < slices; ++j)
        {
            uint16_t a = (uint16_t)(i * cols + j);
            uint16_t b = (uint16_t)(a + 1);
            uint16_t c = (uint16_t)(a + cols);
            uint16_t d = (uint16_t)(c + 1);
            outIdx.push_back(a); outIdx.push_back(c); outIdx.push_back(b);
            outIdx.push_back(b); outIdx.push_back(c); outIdx.push_back(d);
        }
    }
}

static bgfx::ShaderHandle loadShaderBin(const char* path)
{
    FILE* f = fopen(path, "rb");
    if (!f)
    {
        fprintf(stderr, "Failed to open shader: %s\n", path);
        return BGFX_INVALID_HANDLE;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    const bgfx::Memory* mem = bgfx::alloc((uint32_t)size + 1);
    fread(mem->data, 1, size, f);
    mem->data[size] = '\0';
    fclose(f);

    bgfx::ShaderHandle h = bgfx::createShader(mem);
    bgfx::setName(h, path);
    return h;
}

// Read whole file into a vector<uint8_t>. Returns empty vector on failure.
static std::vector<uint8_t> readFileBytes(const char* path)
{
    std::vector<uint8_t> buf;
    FILE* f = fopen(path, "rb");
    if (!f) return buf;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf.resize((size_t)size);
    fread(buf.data(), 1, (size_t)size, f);
    fclose(f);
    return buf;
}

static void imageReleaseCallback(void* /*ptr*/, void* userData)
{
    bimg::imageFree((bimg::ImageContainer*)userData);
}

static bgfx::TextureHandle loadTextureFromPng(const char* path, bx::AllocatorI* alloc)
{
    std::vector<uint8_t> bytes = readFileBytes(path);
    if (bytes.empty())
    {
        fprintf(stderr, "Failed to read texture: %s\n", path);
        return BGFX_INVALID_HANDLE;
    }

    bimg::ImageContainer* img = bimg::imageParse(
        alloc, bytes.data(), (uint32_t)bytes.size());
    if (!img)
    {
        fprintf(stderr, "Failed to decode texture: %s\n", path);
        return BGFX_INVALID_HANDLE;
    }

    const bgfx::Memory* mem = bgfx::makeRef(
        img->m_data, img->m_size, imageReleaseCallback, img);

    bgfx::TextureHandle h = bgfx::createTexture2D(
        (uint16_t)img->m_width, (uint16_t)img->m_height,
        false, 1,
        (bgfx::TextureFormat::Enum)img->m_format,
        BGFX_SAMPLER_NONE, mem);
    bgfx::setName(h, path);
    return h;
}

int main(int argc, char** argv)
{
    printf("renderDemo - Press ESC to exit\n");
    fflush(stdout);

    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit()) return -1;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);

    GLFWwindow* window = glfwCreateWindow(s_width, s_height, "renderDemo - Cube", nullptr, nullptr);
    if (!window) { glfwTerminate(); return -1; }

    glfwSetKeyCallback(window, glfw_key_callback);
    glfwSetFramebufferSizeCallback(window, glfw_framebuffer_size_callback);
    Input::init(window);

    int fbW = 0, fbH = 0;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    s_width = fbW; s_height = fbH;

    HWND hwnd = glfwGetWin32Window(window);

    bgfx::Init init;
    init.platformData.nwh = hwnd;
    init.type = bgfx::RendererType::OpenGL;
    init.resolution.width = s_width;
    init.resolution.height = s_height;
    init.resolution.reset = BGFX_RESET_VSYNC | BGFX_RESET_MSAA_X4;

    if (!bgfx::init(init)) { glfwDestroyWindow(window); glfwTerminate(); return -1; }
    printf("Renderer: %s\n", bgfx::getRendererName(bgfx::getCaps()->rendererType));

    bgfx::setDebug(BGFX_DEBUG_TEXT);
    bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x204060FF, 1.0f, 0);

    // Offscreen FBO（主场景目标）
    createOffscreenFB((uint32_t)s_width, (uint32_t)s_height);

    // ImGui 必须在 bgfx::init 之后初始化（imguiCreate 内部要建 bgfx 资源）
    uiPanelInit(window);
    PosColorNormalTangentVertex::init();

    bx::DefaultAllocator allocator;

    Mesh cubeMesh;
    cubeMesh.vbh = bgfx::createVertexBuffer(
        bgfx::makeRef(s_cubeVertices, sizeof(s_cubeVertices)),
        PosColorNormalTangentVertex::ms_layout);
    cubeMesh.ibh = bgfx::createIndexBuffer(
        bgfx::makeRef(s_cubeTriList, sizeof(s_cubeTriList)));

    Mesh sphereMesh;
    {
        std::vector<PosColorNormalTangentVertex> sv;
        std::vector<uint16_t> si;
        generateUVSphere(24, 48, sv, si);
        sphereMesh.vbh = bgfx::createVertexBuffer(
            bgfx::copy(sv.data(), (uint32_t)(sv.size() * sizeof(PosColorNormalTangentVertex))),
            PosColorNormalTangentVertex::ms_layout);
        sphereMesh.ibh = bgfx::createIndexBuffer(
            bgfx::copy(si.data(), (uint32_t)(si.size() * sizeof(uint16_t))));
    }

    std::vector<Mesh> meshes;
    meshes.resize(2);
    meshes[Scene::kMeshCube]   = cubeMesh;
    meshes[Scene::kMeshSphere] = sphereMesh;

    std::vector<bgfx::TextureHandle> textures;
    textures.push_back(loadTextureFromPng("textures/difa1.png", &allocator));
    textures.push_back(loadTextureFromPng("textures/difa2.png", &allocator));
    textures.push_back(loadTextureFromPng("textures/difa3.png", &allocator));
    for (auto th : textures)
    {
        if (!bgfx::isValid(th))
        {
            fprintf(stderr, "Texture load failed. Run from a directory containing textures/.\n");
            bgfx::shutdown();
            glfwDestroyWindow(window);
            glfwTerminate();
            return -1;
        }
    }

    bgfx::ShaderHandle vsh = loadShaderBin("shaders/glsl/vs_cube.bin");
    bgfx::ShaderHandle fsh = loadShaderBin("shaders/glsl/fs_cube.bin");
    if (!bgfx::isValid(vsh) || !bgfx::isValid(fsh))
    {
        fprintf(stderr, "Shader load failed. Run from a directory containing shaders/glsl/.\n");
        bgfx::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }
    bgfx::ProgramHandle program = bgfx::createProgram(vsh, fsh, true);

    // ----- Outline program (inverted-hull) -----
    bgfx::ShaderHandle vshOutline = loadShaderBin("shaders/glsl/vs_outline.bin");
    bgfx::ShaderHandle fshOutline = loadShaderBin("shaders/glsl/fs_outline.bin");
    if (!bgfx::isValid(vshOutline) || !bgfx::isValid(fshOutline))
    {
        fprintf(stderr, "Outline shader load failed.\n");
        bgfx::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }
    bgfx::ProgramHandle outlineProgram = bgfx::createProgram(vshOutline, fshOutline, true);

    // ----- Post-FX program (fullscreen blit) -----
    bgfx::ShaderHandle vshPost = loadShaderBin("shaders/glsl/vs_post.bin");
    bgfx::ShaderHandle fshPost = loadShaderBin("shaders/glsl/fs_post.bin");
    if (!bgfx::isValid(vshPost) || !bgfx::isValid(fshPost))
    {
        fprintf(stderr, "Post shader load failed.\n");
        bgfx::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }
    bgfx::ProgramHandle postProgram = bgfx::createProgram(vshPost, fshPost, true);

    // ----- Bright extract program (B-3, reuses vs_post) -----
    bgfx::ShaderHandle vshBright = loadShaderBin("shaders/glsl/vs_post.bin");  // 同样 fullscreen tri
    bgfx::ShaderHandle fshBright = loadShaderBin("shaders/glsl/fs_bright.bin");
    if (!bgfx::isValid(vshBright) || !bgfx::isValid(fshBright))
    {
        fprintf(stderr, "Bright shader load failed.\n");
        bgfx::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }
    bgfx::ProgramHandle brightProgram = bgfx::createProgram(vshBright, fshBright, true);

    // ----- Blur program (B-4/5, separable Gaussian) -----
    bgfx::ShaderHandle vshBlur = loadShaderBin("shaders/glsl/vs_post.bin");
    bgfx::ShaderHandle fshBlur = loadShaderBin("shaders/glsl/fs_blur.bin");
    if (!bgfx::isValid(vshBlur) || !bgfx::isValid(fshBlur))
    {
        fprintf(stderr, "Blur shader load failed.\n");
        bgfx::shutdown();
        glfwDestroyWindow(window);
        glfwTerminate();
        return -1;
    }
    bgfx::ProgramHandle blurProgram = bgfx::createProgram(vshBlur, fshBlur, true);

    bgfx::UniformHandle s_texSrc = bgfx::createUniform(
        "s_texSrc", bgfx::UniformType::Sampler);
    bgfx::UniformHandle s_texBloom = bgfx::createUniform(
        "s_texBloom", bgfx::UniformType::Sampler);
    bgfx::UniformHandle u_bloom = bgfx::createUniform(
        "u_bloom", bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_blurDir = bgfx::createUniform(
        "u_blurDir", bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_bloomMix = bgfx::createUniform(
        "u_bloomMix", bgfx::UniformType::Vec4, 1);

    // Fullscreen triangle (3 verts, oversized to cover full clip space [-1,1]²)
    struct PostVertex { float x, y, u, v; };
    static const PostVertex s_fullscreenTri[3] = {
        {-1.0f, -1.0f,  0.0f,  0.0f},
        { 3.0f, -1.0f,  2.0f,  0.0f},
        {-1.0f,  3.0f,  0.0f,  2.0f},
    };
    bgfx::VertexLayout postLayout;
    postLayout.begin()
        .add(bgfx::Attrib::Position,  2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    bgfx::VertexBufferHandle postQuadVbh = bgfx::createVertexBuffer(
        bgfx::makeRef(s_fullscreenTri, sizeof(s_fullscreenTri)),
        postLayout);

    bgfx::UniformHandle s_texPost = bgfx::createUniform(
        "s_texPost", bgfx::UniformType::Sampler);

    bgfx::UniformHandle s_texColor = bgfx::createUniform(
        "s_texColor", bgfx::UniformType::Sampler);
    bgfx::UniformHandle s_texNormal = bgfx::createUniform(
        "s_texNormal", bgfx::UniformType::Sampler);
    bgfx::UniformHandle s_texSpec = bgfx::createUniform(
        "s_texSpec",   bgfx::UniformType::Sampler);

    constexpr int kNumLights = 3;
    bgfx::UniformHandle u_lightPos = bgfx::createUniform(
        "u_lightPos",   bgfx::UniformType::Vec4, kNumLights);
    bgfx::UniformHandle u_lightColor = bgfx::createUniform(
        "u_lightColor", bgfx::UniformType::Vec4, kNumLights);
    bgfx::UniformHandle u_viewPos = bgfx::createUniform(
        "u_viewPos",    bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_sunDir = bgfx::createUniform(
        "u_sunDir",     bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_sunColor = bgfx::createUniform(
        "u_sunColor",   bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_material = bgfx::createUniform(
        "u_material",   bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_cel = bgfx::createUniform(
        "u_cel",        bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_celSpec = bgfx::createUniform(
        "u_celSpec",    bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_outline = bgfx::createUniform(
        "u_outline",      bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_outlineColor = bgfx::createUniform(
        "u_outlineColor", bgfx::UniformType::Vec4, 1);
    bgfx::UniformHandle u_skin = bgfx::createUniform(
        "u_skin", bgfx::UniformType::Vec4, 1);

    // 所有光照/材质/模型调参集中到 Tunables，由 ImGui 面板（tools/ui_panel）实时改写
    static Tunables s_tune;

    int64_t lastTime = bx::getHPCounter();
    int64_t freq = bx::getHPFrequency();

    float spinAngle = 0.0f;

    Camera camera;
    camera.setTarget(0.0f, 0.0f, 0.0f);

    Scene scene;
    // 6 个 cube/sphere 临时禁用 —— 当前只渲染角色模型；保留代码以备恢复
    // scene.addCube  ( 0.0f, 0.0f,  0.0f, 1.0f, 0);  // center  - difa1
    // scene.addSphere( 3.0f, 0.0f,  0.0f, 0.6f, 1);  // +X      - difa2
    // scene.addSphere(-3.0f, 0.0f,  0.0f, 0.6f, 2);  // -X      - difa3
    // scene.addCube  ( 0.0f, 0.0f,  3.0f, 0.6f, 1);  // +Z      - difa2
    // scene.addCube  ( 0.0f, 0.0f, -3.0f, 0.6f, 2);  // -Z      - difa3
    // {
    //     ShapeInstance c;
    //     c.meshId    = Scene::kMeshCube;
    //     c.textureId = 0;                            // top     - difa1
    //     c.position[0] = 0.0f; c.position[1] = 2.5f; c.position[2] = 0.0f;
    //     c.rotation[0] = 0.4f; c.rotation[1] = 0.6f; c.rotation[2] = 0.0f;
    //     c.scale = 0.5f;
    //     scene.addShape(c);
    // }

    // ----- Sakura OBJ model (jk女孩, KissOfWar Chr_Sakura) -----
    // 仅接 BaseColor (D) 图；N/S 贴图后续接入 normal mapping / specular workflow 时再用。
    uint8_t grayPixel[4] = {128, 128, 128, 255};
    bgfx::TextureHandle fallbackTex = bgfx::createTexture2D(
        1, 1, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_SAMPLER_NONE, bgfx::copy(grayPixel, sizeof(grayPixel)));

    auto pushTex = [&](const char* path) {
        textures.push_back(loadTextureFromPng(path, &allocator));
        return (int)textures.size() - 1;
    };
    int idxBody    = pushTex("models/Sakura/Sakura_Body_D.tga");
    int idxEye     = pushTex("models/Sakura/Sakura_Eye_D.tga");
    int idxEyelash = pushTex("models/Sakura/Sakura_Eyeash_D.tga");
    int idxHair    = pushTex("models/Sakura/Sakura_Hair_D.tga");
    int idxHead    = pushTex("models/Sakura/Sakura_Head_D.tga");
    int idxOther   = pushTex("models/Sakura/Sakura_Other_D.tga");
    int idxBodyN    = pushTex("models/Sakura/Sakura_Body_N.tga");
    int idxEyeN     = pushTex("models/Sakura/Sakura_Eye_N.tga");
    int idxEyelashN = pushTex("models/Sakura/Sakura_Eyeash_N.tga");
    int idxHairN    = pushTex("models/Sakura/Sakura_Hair_N.tga");
    int idxHeadN    = pushTex("models/Sakura/Sakura_Head_N.tga");
    int idxOtherN   = pushTex("models/Sakura/Sakura_Other_N.tga");
    // S 贴图只有 4 个材质有（Eye/Eyelash 没 S 贴图，下面用白贴图兜底）
    int idxBodyS    = pushTex("models/Sakura/Sakura_Body_S.tga");
    int idxHairS    = pushTex("models/Sakura/Sakura_Hair_S.tga");
    int idxHeadS    = pushTex("models/Sakura/Sakura_Head_S.tga");
    int idxOtherS   = pushTex("models/Sakura/Sakura_Other_S.tga");
    textures.push_back(fallbackTex);
    int idxFallback = (int)textures.size() - 1;

    // 1×1 flat normal (RGBA = 128,128,255,255) → 解码成 (0,0,1) tangent space → 不扰动 N。
    // 用于 cube/sphere（如果将来重启用）和万一某 submesh 的 normal map 缺失时的安全 fallback。
    uint8_t flatNormalPixel[4] = {128, 128, 255, 255};
    bgfx::TextureHandle flatNormalTex = bgfx::createTexture2D(
        1, 1, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_SAMPLER_NONE, bgfx::copy(flatNormalPixel, sizeof(flatNormalPixel)));
    textures.push_back(flatNormalTex);
    int idxFlatNormal = (int)textures.size() - 1;

    // 1×1 全白：spec map 缺失时的 fallback（让 fs 采样到 1.0 = 全 spec 强度）
    uint8_t whitePixel[4] = {255, 255, 255, 255};
    bgfx::TextureHandle whiteTex = bgfx::createTexture2D(
        1, 1, false, 1, bgfx::TextureFormat::RGBA8,
        BGFX_SAMPLER_NONE, bgfx::copy(whitePixel, sizeof(whitePixel)));
    textures.push_back(whiteTex);
    int idxWhite = (int)textures.size() - 1;

    // QWQ.mtl 里材质名是 Material__25..30；mesh_loader 把材质名小写后做子串匹配。
    // slotIdx 顺序须跟 Tunables.modelMat[] 严格一致（B1.5 per-submesh spec 用）。
    // 每行：keyword, D 贴图 idx, N 贴图 idx, S 贴图 idx, slotIdx
    // Eye/Eyelash 没有 S 贴图——指向 idxWhite（1×1 白）让 fs 始终能采到全 spec。
    std::vector<MaterialSlot> sakuraSlots = {
        {"material__25", idxBody,    idxBodyN,    idxBodyS,  0},  // Body
        {"material__26", idxEye,     idxEyeN,     idxWhite,  1},  // Eye  (无 S 图)
        {"material__27", idxEyelash, idxEyelashN, idxWhite,  2},  // Eyelash (无 S 图)
        {"material__28", idxHair,    idxHairN,    idxHairS,  3},  // Hair
        {"material__29", idxHead,    idxHeadN,    idxHeadS,  4},  // Head
        {"material__30", idxOther,   idxOtherN,   idxOtherS, 5},  // Other (clothes/accessories)
    };

    LoadedModel sakura;
    if (!loadObjModel("models/Sakura/QWQ.obj", "models/Sakura/",
                      sakuraSlots, idxFallback,
                      PosColorNormalTangentVertex::ms_layout, sakura))
    {
        fprintf(stderr, "Sakura load failed; continuing with cubes/spheres only\n");
    }

    while (!s_exit && !glfwWindowShouldClose(window))
    {
        glfwPollEvents();
        Input::newFrame();

        float scrollDelta = Input::getScrollDelta();
        uiPanelBeginFrame(window, s_width, s_height, scrollDelta);
        uiPanelDraw(s_tune);

        int64_t now = bx::getHPCounter();
        float dt = (float)(now - lastTime) / (float)freq;
        lastTime = now;

        if (s_tune.modelSpin) spinAngle += dt * s_tune.spinSpeed;
        for (auto& inst : scene.instances())
        {
            inst.rotation[1] = spinAngle;
        }

        float mdx = 0.0f, mdy = 0.0f;
        Input::getMouseDelta(mdx, mdy);
        if (!uiPanelWantsMouse() && Input::isMouseDown(GLFW_MOUSE_BUTTON_LEFT))
        {
            camera.orbit(-mdx * s_tune.orbitSensitivity, -mdy * s_tune.orbitSensitivity);
        }

        if (scrollDelta != 0.0f && !uiPanelWantsMouse()) camera.zoom(scrollDelta);

        if (!uiPanelWantsKeyboard())
        {
            float panR = 0.0f, panF = 0.0f;
            if (Input::isKeyDown(GLFW_KEY_W)) panF += 1.0f;
            if (Input::isKeyDown(GLFW_KEY_S)) panF -= 1.0f;
            if (Input::isKeyDown(GLFW_KEY_D)) panR += 1.0f;
            if (Input::isKeyDown(GLFW_KEY_A)) panR -= 1.0f;
            if (panR != 0.0f || panF != 0.0f)
            {
                float speed = s_tune.panSpeed * dt * camera.getDistance() * 0.2f;
                camera.panTarget(panR * speed, panF * speed);
            }
        }

        float view[16], proj[16];
        camera.getViewMatrix(view);
        bx::mtxProj(proj, camera.fovDeg, (float)s_width/(float)s_height,
                    camera.nearPlane, camera.farPlane,
                    bgfx::getCaps()->homogeneousDepth);

        // ---- Render pipeline view 编排 ----
        // bgfx 默认按 view id 升序处理；ID 必须跟依赖链一致：
        //   v0 scene | v1 bright | v2..v9 = 4×(H+V) blur ping-pong | v10 composite
        // iterations < 4 时多余 view 只 touch 不 submit。
        constexpr int kBlurViewBase  = 2;
        constexpr int kMaxBloomIters = 4;
        constexpr int kCompositeView = kBlurViewBase + kMaxBloomIters * 2;  // = 10

        // View 0：主场景 → offscreen FBO（clear alpha=0 给 mask outline 用）
        bgfx::setViewFrameBuffer(0, s_offscreenFB);
        bgfx::setViewClear(0, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x20406000, 1.0f, 0);
        bgfx::setViewTransform(0, view, proj);
        bgfx::setViewRect(0, 0, 0, (uint16_t)s_width, (uint16_t)s_height);
        bgfx::touch(0);

        // View 1：bloom bright extract → bright FBO（半分辨率）
        bgfx::setViewFrameBuffer(1, s_brightFB);
        bgfx::setViewClear(1, BGFX_CLEAR_COLOR, 0x00000000, 1.0f, 0);
        bgfx::setViewRect(1, 0, 0, (uint16_t)s_brightW, (uint16_t)s_brightH);
        bgfx::touch(1);

        // Views 2..9：blur ping-pong (H/V 交替)。每对 view 写 ping 再写 pong。
        for (int i = 0; i < kMaxBloomIters; ++i)
        {
            int vH = kBlurViewBase + i * 2;
            int vV = vH + 1;
            bgfx::setViewFrameBuffer(vH, s_pingFB);
            bgfx::setViewClear(vH, BGFX_CLEAR_COLOR, 0x00000000, 1.0f, 0);
            bgfx::setViewRect(vH, 0, 0, (uint16_t)s_brightW, (uint16_t)s_brightH);
            bgfx::touch(vH);
            bgfx::setViewFrameBuffer(vV, s_pongFB);
            bgfx::setViewClear(vV, BGFX_CLEAR_COLOR, 0x00000000, 1.0f, 0);
            bgfx::setViewRect(vV, 0, 0, (uint16_t)s_brightW, (uint16_t)s_brightH);
            bgfx::touch(vV);
        }

        // View 10：composite (scene + blurred bloom) → backbuffer
        bgfx::setViewFrameBuffer(kCompositeView, BGFX_INVALID_HANDLE);
        bgfx::setViewClear(kCompositeView, BGFX_CLEAR_NONE);
        bgfx::setViewRect(kCompositeView, 0, 0, (uint16_t)s_width, (uint16_t)s_height);
        bgfx::touch(kCompositeView);

        float camPos[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        camera.getPosition(camPos);
        bgfx::setUniform(u_lightPos,   &s_tune.lightPos[0][0],   kNumLights);
        bgfx::setUniform(u_lightColor, &s_tune.lightColor[0][0], kNumLights);
        bgfx::setUniform(u_viewPos,    camPos);
        bgfx::setUniform(u_sunDir,     s_tune.sunDir);
        bgfx::setUniform(u_sunColor,   s_tune.sunColor);
        const float matVec[4] = { s_tune.matAmbient, s_tune.matSpecCoef, s_tune.matShininessLog2, 0.0f };
        bgfx::setUniform(u_material, matVec);
        const float celVec[4] = {
            s_tune.celEnabled ? 1.0f : 0.0f,
            s_tune.celDiffThreshold,
            s_tune.celDiffSoftness,
            s_tune.diffNormalSmooth
        };
        const float celSpecVec[4] = {
            s_tune.celApplyToSpec ? 1.0f : 0.0f,
            s_tune.celSpecThreshold,
            s_tune.celSpecSoftness,
            0.0f
        };
        bgfx::setUniform(u_cel,     celVec);
        bgfx::setUniform(u_celSpec, celSpecVec);
        const float skinVec[4] = {
            s_tune.skinWrap, s_tune.skinSssIntensity, 0.0f, 0.0f
        };
        bgfx::setUniform(u_skin, skinVec);

        // Outline uniforms（被 fs_post 消费；放在 Sakura 块外因为 post pass 跟模型解耦）。
        // pulseFactor: pulse 关 = 1（恒定）；pulse 开 = 0..1 sine 呼吸。
        float elapsed = (float)((double)(now - 0) / (double)freq);  // 大致 wall clock 秒数
        float pulseFactor = 1.0f;
        if (s_tune.outlinePulse)
        {
            pulseFactor = 0.5f + 0.5f * sinf(elapsed * s_tune.outlinePulseSpeed);
        }
        const float outlineVecPost[4] = {
            s_tune.outlineEnabled ? 1.0f : 0.0f,
            s_tune.outlineWidth,
            s_tune.outlineThreshold,
            pulseFactor
        };
        const float outlineColorVecPost[4] = {
            s_tune.outlineColor[0], s_tune.outlineColor[1], s_tune.outlineColor[2],
            s_tune.outlineOpacity
        };
        bgfx::setUniform(u_outline,      outlineVecPost);
        bgfx::setUniform(u_outlineColor, outlineColorVecPost);

        if (bgfx::isValid(program))
        {
            scene.drawAll(0, program, meshes, textures, s_texColor);
        }

        if (!sakura.submeshes.empty())
        {
            float scaleM[16], rotY[16], trans[16], tmp[16], modelTx[16];
            bx::mtxScale(scaleM, s_tune.modelScale);
            bx::mtxRotateY(rotY, bx::kPi + spinAngle);
            bx::mtxTranslate(trans, s_tune.modelPos[0], s_tune.modelPos[1], s_tune.modelPos[2]);
            bx::mtxMul(tmp, scaleM, rotY);
            bx::mtxMul(modelTx, tmp, trans);

            // Outline 现在走 fs_post 的 mask-based post-FX；u_outline / u_outlineColor 在循环顶部已设。
            // 旧的 inverted-hull 路径暂留代码备查（thin geometry 副作用，已废弃）：
            // drawOutlinePass(0, outlineProgram, sakura, modelTx);

            PerMaterialSpec perSlot[Tunables::kModelMatCount];
            for (int i = 0; i < Tunables::kModelMatCount; ++i)
            {
                perSlot[i].specCoef      = s_tune.modelMat[i].specCoef;
                perSlot[i].shininessLog2 = s_tune.modelMat[i].shininessLog2;
                perSlot[i].shadingModel  = (float)s_tune.modelMat[i].shadingModel;
            }

            drawLoadedModel(0, program, sakura, modelTx,
                            s_texColor, s_texNormal, s_texSpec,
                            textures, flatNormalTex, whiteTex,
                            u_material, s_tune.matAmbient,
                            perSlot, Tunables::kModelMatCount);
        }

        // ===== Bloom pipeline (bright extract + N×(H+V) blur ping-pong) =============
        // Bypass=true 时 fs_bright pass-through 整张图 → 最后 pong = 全场景模糊版。
        // 每次 H+V 迭代 sigma *√2，多次小半径 blur 远比单次大半径平滑（无 banding 环）。
        const float bloomVec[4] = {
            s_tune.bloomThreshold,
            s_tune.bloomBypassThreshold ? 1.0f : 0.0f,
            0.0f, 0.0f
        };
        // step=1：每 tap 一个 texel 步长（密集采样，无 gap）。z 字段保留给将来 fine-tune。
        const float blurDirH[4] = { 1.0f / float(s_brightW), 0.0f, 1.0f, 0.0f };
        const float blurDirV[4] = { 0.0f, 1.0f / float(s_brightH), 1.0f, 0.0f };

        // View 1: bright extract from offscreen color
        bgfx::setUniform(u_bloom, bloomVec);
        bgfx::setVertexBuffer(0, postQuadVbh);
        bgfx::setTexture(0, s_texSrc, s_offscreenColor);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(1, brightProgram);

        // Iterations × (H+V) ping-pong。第一次 H 读 bright，之后 H 都读 pong（上次 V 的输出）。
        // 终态：s_pongColor 含最终模糊结果。
        const int iters = (s_tune.bloomBlurIterations < 1) ? 1
                       : (s_tune.bloomBlurIterations > kMaxBloomIters) ? kMaxBloomIters
                       : s_tune.bloomBlurIterations;
        bgfx::TextureHandle blurReadSrc = s_brightColor;
        for (int i = 0; i < iters; ++i)
        {
            int vH = kBlurViewBase + i * 2;
            int vV = vH + 1;

            // H 横向：blurReadSrc → ping
            bgfx::setUniform(u_blurDir, blurDirH);
            bgfx::setVertexBuffer(0, postQuadVbh);
            bgfx::setTexture(0, s_texSrc, blurReadSrc);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
            bgfx::submit(vH, blurProgram);

            // V 纵向：ping → pong
            bgfx::setUniform(u_blurDir, blurDirV);
            bgfx::setVertexBuffer(0, postQuadVbh);
            bgfx::setTexture(0, s_texSrc, s_pingColor);
            bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
            bgfx::submit(vV, blurProgram);

            blurReadSrc = s_pongColor;  // 下一次 H 读 pong（上一轮 V 的结果）
        }

        // ===== Composite (scene + blurred bloom) → backbuffer =======================
        const float bloomMixVec[4] = {
            s_tune.bloomIntensity,
            s_tune.bloomEnabled ? 1.0f : 0.0f,
            0.0f, 0.0f
        };
        bgfx::setUniform(u_bloomMix, bloomMixVec);
        bgfx::setVertexBuffer(0, postQuadVbh);
        bgfx::setTexture(0, s_texPost,  s_offscreenColor);
        bgfx::setTexture(1, s_texBloom, s_pongColor);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(kCompositeView, postProgram);

        bgfx::dbgTextClear();
        tools::perfOverlay();

        uiPanelEndFrame();
        bgfx::frame();
    }

    destroyOffscreenFB();
    bgfx::destroy(postQuadVbh);
    bgfx::destroy(u_bloomMix);
    bgfx::destroy(u_blurDir);
    bgfx::destroy(u_bloom);
    bgfx::destroy(s_texBloom);
    bgfx::destroy(s_texSrc);
    bgfx::destroy(s_texPost);
    bgfx::destroy(s_texColor);
    bgfx::destroy(s_texNormal);
    bgfx::destroy(s_texSpec);
    bgfx::destroy(u_skin);
    bgfx::destroy(u_outlineColor);
    bgfx::destroy(u_outline);
    bgfx::destroy(u_celSpec);
    bgfx::destroy(u_cel);
    bgfx::destroy(u_material);
    bgfx::destroy(u_sunColor);
    bgfx::destroy(u_sunDir);
    bgfx::destroy(u_viewPos);
    bgfx::destroy(u_lightColor);
    bgfx::destroy(u_lightPos);
    bgfx::destroy(blurProgram);
    bgfx::destroy(brightProgram);
    bgfx::destroy(postProgram);
    bgfx::destroy(outlineProgram);
    bgfx::destroy(program);
    destroyLoadedModel(sakura);
    for (auto th : textures)
    {
        if (bgfx::isValid(th)) bgfx::destroy(th);
    }
    for (const auto& m : meshes)
    {
        if (bgfx::isValid(m.ibh)) bgfx::destroy(m.ibh);
        if (bgfx::isValid(m.vbh)) bgfx::destroy(m.vbh);
    }
    uiPanelShutdown();
    bgfx::shutdown();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
