# RuntimeRendering — bgfx 实时角色渲染器

学习项目。基于 bgfx 在单 forward pass + 后处理基础上实现一套消费级角色渲染管线，所有特性运行时可通过 ImGui 实时调参。

## 已实现特性

### 着色与材质
- **B1** Albedo（base color）贴图采样
- **B1.5** per-submesh 镜面参数（每材质独立 specCoef + shininess）
- **B2** Normal map + 自动 tangent 计算（UV gradient）+ TBN 在 fragment 内重正交
- **B5** Specular map（per-pixel reflectance mask，调制 F0）
- **B6** Hair anisotropic specular（Kajiya-Kay 沿 tangent 拉条高光）
- **B7** Skin SSS-fake（wrap diffuse + terminator Gaussian 暖色 bleed）
- **B3** PBR BRDF（GGX D + Schlick Fresnel + Smith G + (1-F) 能量守恒）

### 后处理（FBO 多 pass）
- **Selection outline** mask-based 描边（character alpha=1 / bg=0；fs_post 8-tap 环形邻居采样，Dota/Diablo 选中光晕风格）
- **Bloom** bright extract → ping-pong N×(H+V) 高斯模糊 → additive composite
- **Bypass threshold 模式** — 整场景过 Gaussian blur，软焦/朦胧滤镜

### 风格化
- **Cel-shading** smoothstep 切两段，diff/spec 各自阈值与软度独立
- **Diff N smoothing** diffuse 用平滑顶点法线、spec 用扰动法线（Genshin 路线；cel 边界平滑 + 皮肤柔化两用）

### 架构
- Forward + post-FX 多 pass：scene → offscreen FBO → bloom 三连 (bright/H/V) → composite (含 outline) → backbuffer
- 5 view chain（v0 scene / v1 bright / v2-9 ping-pong blur / v10 composite）
- ImGui Tunables 集中管理所有运行时可调参数

## 文件结构

```
renderDemo/                 主项目源
  main.cpp                  入口、bgfx 初始化、render loop、view 编排
  camera.{h,cpp}            orbit camera + WASD pan
  input.{h,cpp}             GLFW 输入封装
  scene.{h,cpp}             cube/sphere instance 容器（当前 disabled）
  mesh_loader.{h,cpp}       OBJ + MTL 解析 + tangent 计算 + per-submesh 切分
  model_render.{h,cpp}      LoadedModel 提交（3-sampler：color/normal/spec，per-submesh material）
  varying.def.sc            shader varyings
  vs_cube.sc / fs_cube.sc   主 character shader（PBR + Kajiya-Kay + SSS + Cel）
  vs_post.sc / fs_post.sc   post-FX composite（mask outline + bloom additive）
  fs_bright.sc              bloom bright extract（支持 bypass threshold）
  fs_blur.sc                separable 9-tap Gaussian blur
  vs_outline.sc / fs_outline.sc  inverted-hull outline（已废弃但代码备查）
  tools/
    ui_panel.{h,cpp}        ImGui Tunables 面板
    perf_overlay.{h,cpp}    FPS overlay（左上角 dbgText）

src/
  bx_thread_patched.cpp     bgfx.cmake 拉的 bx thread.cpp 必须 patch（见下方 Windows hack）
  main.cpp                  早期 bgfx 测试入口（renderer target）

shaders/                    早期测试 shader（renderDemo 实际用 renderDemo/ 内的）
thirdparty/
  tiny_obj_loader.h         OBJ loader（vendored 单 header）
CMakeLists.txt              build config
README_BUILD.md             详细构建说明
bgfx_renderer_plan.md       项目原始阶段规划
逆向.txt                    Lookdev 反推工作流计划（未施工）
```

## 快速构建

详见 [`README_BUILD.md`](README_BUILD.md)。简版：

```bash
# 1. 把 bgfx 克隆到本仓库的 bgfx/ 子目录
git clone https://github.com/bkaradzic/bgfx.git bgfx

# 2. 准备模型（可选；不放也能 build，但 main.cpp 加载会失败）
# 默认期望：art/<folder>/<obj+mtl+textures>，更新 main.cpp 里加载路径
# 项目原始模型是 KissOfWar Sakura（OBJ + 6 张 D + 6 张 N + 4 张 S TGA）

# 3. 配置 + 构建（Windows + MSVC）
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target renderDemo

# 4. 运行
./build/bin/Release/renderDemo.exe
```

CMake 会自动 FetchContent 拉取：bx、bimg、glfw 3.4、glm 1.0.1、bgfx.cmake（用于 shaderc 工具链）。
**注意**：bx / bimg 已 pin 到具体 commit（防 upstream master 漂移挂 build），详见 CMakeLists.txt 注释。

## ImGui 旋钮总览

| 折叠头 | 控制内容 |
|------|------|
| Lights | 3 盏 RGB 点光：位置 / range / 颜色 / 强度 |
| Sun | 太阳方向光：方向 / 颜色 / 强度 |
| Material (cube/sphere) | 全局 ambient / spec coef / shininess（仅作用于未走 drawLoadedModel 的几何） |
| Model materials | per-submesh：spec coef / shininess / shading model（Blinn-Phong / Kajiya-Kay / Skin SSS） |
| Outline (post-FX selection) | enable / 宽度 / 颜色 / 不透明度 / pulse 开关 + 速率 |
| Bloom | threshold / intensity / iterations(1-4) / bypass threshold 模式 |
| Skin (SSS fake) | wrap 强度 / SSS bleed 强度 |
| Cel shading | enable / diff 阈值+软度 / spec 阈值+软度 / Diff N smoothing |
| Model | 角色 transform：scale / 位置 / spin 开关 / spin 速度 |
| Camera | orbit 灵敏度 / WASD pan 速度 |

## Windows MSVC 三处必要 hack

**这三个删任意一个都会让 build 莫名其妙挂掉。**

1. **`add_compile_options(/utf-8)`** — 中文项目路径必须。bgfx.cmake 生成的 `vertexlayout.cpp` 用绝对路径 `#include`，MSVC 中文 locale 默认 CP936 把 UTF-8 当 GBK 读 → 路径乱码 → C1083。
2. **`configure_file(src/bx_thread_patched.cpp → bgfx_cmake/bx/src/thread.cpp COPYONLY)`** — bx 的 thread.cpp 在 `/EHs-c-` 下 `__try/__except` + RAII 触发 C2712，必须把 SEH 块 patch 掉。
3. **`FetchContent_Declare(bx/bimg ...)` 必须 pin 到具体 commit** — bx upstream master 已删 `bx/uint32_t.h`，bimg master 切过 simd 接口；跟漂会突然 build 挂且报错跟业务代码无关。当前 pin 到与 bgfx.cmake 配套的 commit，见 CMakeLists.txt。

## 已知局限

- 没有真阴影（要 shadow map pass）
- 没有真 HDR（offscreen RGBA8，bloom 是伪 HDR——sRGB 空间做 threshold 提亮）
- Cube/Sphere 路径已注释（场景只渲染加载的角色模型）
- Skinning + 动画跳过（学习项目目标外）
- bgfx 子目录需要单独 clone（避免 1GB 体积上限）

## 后续候选（暂停状态）

- **Lookdev 反推工作流**：见 `逆向.txt`。球体 + 独立 fs_lookdev.sc，给参考图反推渲染配方
- **Stage 4**：skinning（Linear Blend Skinning）+ 动画 runtime（如果想动）
- **真阴影**：shadow map pass，FBO 架构已具备
- **HDR + Tonemap**：换 RGBA16F offscreen + ACES tonemap
- **真 outline depth-edge post-FX**：在现有 FBO 架构上加 depth buffer 边缘检测

## 参考

- [bgfx](https://github.com/bkaradzic/bgfx)
- [bgfx.cmake](https://github.com/bkaradzic/bgfx.cmake)
- [tinyobjloader](https://github.com/tinyobjloader/tinyobjloader)
- [Real-Time Rendering 4th Edition](https://www.realtimerendering.com/) — PBR/BRDF 基础
- [Filament Documentation](https://google.github.io/filament/Filament.html) — 现代 PBR 实现参考
