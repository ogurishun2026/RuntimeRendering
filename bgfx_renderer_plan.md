# 基于 bgfx 的实时 3D 渲染器 —— 架构设计与开发计划

> 日期：2026-04-29
> 目标：基于 bgfx 抽象层构建跨平台实时渲染器，支持 OpenGL 与 Vulkan 后端。

---

## 一、核心架构设计

### 1.1 bgfx 的定位与原理

bgfx 是一个**跨平台图形 API 抽象层（Rendering Abstraction Layer）**，核心设计哲学如下：

- **平台无关的 API**：渲染代码调用 bgfx 的 API，bgfx 内部根据编译目标自动选择后端（OpenGL、Vulkan、DirectX 11/12、Metal、WebGPU）。
- **命令缓冲模式（Command Buffer）**：所有渲染调用（如 `bgfx::submit`、`bgfx::setTexture`）被记录到内部命令缓冲中，在 `bgfx::frame()` 时批量提交给 GPU。这天然支持多线程录制。
- **视图系统（View System）**：通过 `ViewId` 来组织渲染顺序和分层。视图可以设置独立的 Frame Buffer、清除颜色/深度/模板、视口和投影矩阵。视图 ID 越小，越早渲染，天然支持排序。
- **不管理窗口**：bgfx 只负责渲染，需要用 GLFW、SDL 或原生 API 创建窗口并获取句柄（HWND、X11 Window 等）传给 bgfx 初始化。

### 1.2 渲染器整体架构图（逻辑分层）

```
┌─────────────────────────────────────────────────┐
│                 Application Layer                │
│          (场景编辑、游戏逻辑、UI交互)              │
├─────────────────────────────────────────────────┤
│                 Render Engine                    │
│  ┌─────────┐ ┌─────────┐ ┌─────────┐           │
│  │ Scene   │ │ Material│ │ Render  │           │
│  │ Graph   │ │ System  │ │ Pipeline│           │
│  └────┬────┘ └────┬────┘ └────┬────┘           │
├───────┼───────────┼───────────┼─────────────────┤
│       │           │           │                  │
│  ┌────▼───────────▼───────────▼────┐            │
│  │      Renderer Backend           │            │
│  │  (封装 bgfx API, 资源管理)       │            │
│  └──────────────┬──────────────────┘            │
├─────────────────┼───────────────────────────────┤
│                 ▼                                │
│  ┌─────────────────────────────────────┐        │
│  │              bgfx                   │        │
│  │  (Command Buffer, View Sorting,     │        │
│  │   Platform Backend Selection)       │        │
│  └──────────────┬──────────────────────┘        │
├─────────────────┼───────────────────────────────┤
│                 ▼                                │
│  ┌─────────────────────────────────────┐        │
│  │   OpenGL / Vulkan / D3D11 / Metal   │        │
│  │         (Graphics Driver)           │        │
│  └─────────────────────────────────────┘        │
└─────────────────────────────────────────────────┘
```

---

## 二、核心模块设计与原理

### 2.1 平台与系统层 (Platform Layer)

**职责**：窗口创建、事件循环、输入处理、时钟/计时器、文件系统抽象。

**与 bgfx 的衔接**：
- 使用 GLFW（推荐）或 SDL2 创建窗口。
- 获取原生窗口句柄（Windows: `HWND`，Linux: `X11 Window / Wayland surface`，macOS: `NSWindow`）。
- 调用 `bgfx::Init` 设置 `platformData.nwh`（Native Window Handle）和分辨率。
- 主循环中每帧调用 `bgfx::reset(width, height, flags)` 处理窗口大小变化。

**原理**：bgfx 内部需要知道渲染目标表面（Swap Chain）关联的 OS 窗口，才能创建正确的 Swap Chain 或 Frame Buffer。

### 2.2 渲染后端封装 (Renderer Backend)

这是封装 bgfx 的核心层，对外提供更高级的 C++ API。

| 封装模块 | 对应 bgfx API | 设计要点 |
|---|---|---|
| **GPU Device** | `bgfx::init`, `bgfx::shutdown`, `bgfx::reset`, `bgfx::frame` | 单例或 Context，管理生命周期。可选择强制 Vulkan 或 OpenGL。 |
| **Shader** | `bgfx::ShaderHandle`, `bgfx::createShader`, `bgfx::destroy` | bgfx 使用自己的 Shader 二进制格式（.bin）。需编写 GLSL/HLSL 源码，用 `shaderc` 工具编译成不同后端的二进制。 |
| **Material/Program** | `bgfx::ProgramHandle` | 封装 Vertex Shader + Fragment Shader，管理 Uniform 缓存。 |
| **Texture** | `bgfx::TextureHandle`, `bgfx::createTexture2D/3D/Cube` | 支持从文件加载（PNG/JPG/HDRI），自动 mipmap，多种格式（RGBA8, RGBA16F, Depth24 等）。 |
| **Buffer** | `bgfx::VertexBufferHandle`, `bgfx::IndexBufferHandle`, `bgfx::DynamicVertexBufferHandle` | 封装顶点/索引数据。支持静态和动态缓冲区（用于粒子、骨骼动画蒙皮）。 |
| **Uniform** | `bgfx::UniformHandle` | 对应 Shader 中的 `uniform vec4`, `uniform sampler2D` 等。需要预注册名称。 |
| **Frame Buffer** | `bgfx::FrameBufferHandle` | 离屏渲染目标，用于延迟渲染、Shadow Map、后处理。 |
| **State** | `bgfx::setState` | 深度测试、混合模式、背面剔除、线框模式的封装。 |

**Shader 编译原理**：
bgfx 不运行时编译 GLSL/Vulkan SPIR-V。流程如下：
1. 用 GLSL/HLSL 编写 Shader 源码。
2. 使用 bgfx 提供的 `shaderc`（Shader Compiler）工具，根据目标后端编译：
   - OpenGL → 内部 GLSL 变体
   - Vulkan → SPIR-V
   - DirectX → DXBC/DXIL
3. 运行时加载编译后的 `.bin` 文件。

这意味着项目需要一个**着色器构建系统**（如 CMake Custom Command 或 Python 脚本）在编译项目前预处理 Shader。

### 2.3 场景图 (Scene Graph)

**职责**：管理场景中的实体、变换层级、相机、灯光。

**设计**：
- 使用 Entity-Component-System (ECS) 或传统的 Node 树。
- 每个实体包含：Transform（位置、旋转、缩放）、MeshRenderer（网格引用 + 材质引用）、Camera、Light 等组件。
- 场景图负责每帧计算**世界变换矩阵**（从根节点自顶向下遍历，父节点矩阵 × 子节点本地矩阵）。

**与渲染的衔接**：
- 遍历场景图，收集所有可见的 MeshRenderer 和对应的 Transform。
- 将收集结果打包成 `RenderQueue`（渲染队列），交给 Render Pipeline 处理。

### 2.4 渲染管线 (Render Pipeline)

渲染器的“大脑”，决定**按什么顺序、用什么技术**绘制画面。

**前向渲染 (Forward Rendering)** —— 基础阶段
1. **Shadow Pass**（可选）：为每个光源渲染 Shadow Map（使用 Frame Buffer，仅写入深度）。
2. **Opaque Pass**：绘制不透明物体。遍历 RenderQueue，按材质排序减少状态切换，提交 `bgfx::submit`。
3. **Skybox Pass**：绘制天空盒（使用 Cube Texture）。
4. **Transparent Pass**：按与相机距离从远到近排序，绘制透明物体。
5. **Post-Process Pass**（可选）：全屏后处理（Bloom、Tone Mapping、FXAA），将结果绘制到 Back Buffer。

**延迟渲染 (Deferred Rendering)** —— 高级阶段
1. **G-Buffer Pass**：将 Albedo、Normal、Roughness/Metallic、Depth 写入多个 Render Target（MRT，Multiple Render Targets）。
2. **Lighting Pass**：绑定 G-Buffer 纹理作为输入，使用全屏四边形或 Tiled/Compute 方式计算光照。
3. **Transparency / Skybox Pass**：前向渲染透明物体。
4. **Post-Process Pass**。

**原理**：bgfx 的 View 系统天然适合多 Pass 管线：

```cpp
// View 0: Shadow Map
bgfx::setViewFrameBuffer(0, shadowFB);
bgfx::setViewClear(0, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
bgfx::touch(0); // 确保 View 0 被处理
// ... 提交阴影物体到 View 0

// View 1: G-Buffer / Opaque
bgfx::setViewFrameBuffer(1, gbufferFB);
bgfx::setViewClear(1, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, ...);
bgfx::touch(1);
// ... 提交不透明物体到 View 1

// View 2: Lighting
bgfx::setViewFrameBuffer(2, BGFX_INVALID_HANDLE); // 默认 Back Buffer
// ... 提交全屏 Quad 到 View 2
```

### 2.5 材质与 Shader 系统

**材质 (Material)**：定义物体表面的光学属性。
- 引用一个 Shader Program。
- 维护 Uniform 值（如 BaseColor、Metallic、Roughness）。
- 维护纹理槽位（Albedo Map、Normal Map、ORM Map）。

**Shader 变体 (Shader Variants)**：
实际项目中一个 Shader 通常有多个变体（如是否启用阴影、是否使用法线贴图、骨骼动画蒙皮数量）。可以通过：
- 宏定义 + 编译多个 `.bin` 文件。
- 或在 Shader 内部用 Uniform 分支（性能较差，不推荐高频使用）。

### 2.6 资源管理 (Resource Management)

**职责**：加载、缓存、释放模型、纹理、Shader。

**设计**：
- 使用引用计数或句柄池管理 bgfx 资源生命周期。
- 异步加载纹理和模型（避免阻塞主线程）。
- 统一的资源路径管理（如 `res/shaders/`, `res/textures/`, `res/models/`）。

**模型加载**：推荐集成 `tinygltf` 或 `assimp` 来加载 GLTF/GLB、OBJ 等格式，提取顶点和索引数据上传到 bgfx Buffer。

---

## 三、OpenGL 与 Vulkan 的支持机制

bgfx 内部已经处理了绝大部分跨平台差异。需要关注的点：

| 方面 | bgfx 的处理 | 需要做的 |
|---|---|---|
| **Shader 格式** | bgfx `shaderc` 将 GLSL 编译为后端特定二进制（Vulkan 用 SPIR-V，OpenGL 用内部 GLSL）。 | 在构建脚本中调用 `shaderc`，根据当前编译目标传入正确的 `--platform` 参数。 |
| **坐标系** | bgfx 使用**左手坐标系**，Clip Space Z 范围是 `[0, 1]`（与 Vulkan、D3D 一致，与 OpenGL 默认 `[-1, 1]` 不同）。 | 投影矩阵（如 `glm::perspectiveLH_ZO` 或自己计算）必须使用 `[0,1] Z` 范围。 |
| **纹理坐标原点** | bgfx 内部在 OpenGL 后端会自动翻转 Y 轴纹理坐标，保证用户视角一致。 | 无需处理，但注意 Frame Buffer 离屏渲染时可能涉及 UV 翻转。 |
| **多重采样** | 通过 `bgfx::reset` 的 flags 开启 `BGFX_RESET_MSAA_X4` 等。 | 封装在 Device 初始化中。 |
| **Swap Chain** | bgfx 内部创建。 | 只需提供窗口句柄。 |
| **调试/验证层** | bgfx 支持 `BGFX_CONFIG_DEBUG` 宏，Vulkan 后端可开启 Validation Layer。 | 在 Debug 构建中开启。 |

**强制选择后端**：

```cpp
bgfx::Init init;
init.type = bgfx::RendererType::Vulkan; // 或 OpenGL
init.resolution.width = width;
init.resolution.height = height;
bgfx::init(init);
```

---

## 四、主循环与每帧流程

```
1. 窗口事件处理 (Poll Events)
2. 计时器更新 (Delta Time)
3. 场景更新 (逻辑、动画、物理)
4. 相机更新 (View Matrix, Projection Matrix)
5. 渲染管线执行：
   a. 场景裁剪/收集 (Culling & RenderQueue Build)
   b. 按 Pass 顺序设置 bgfx::View
   c. 对每个 RenderItem 调用 bgfx::setVertexBuffer / setIndexBuffer
   d. 设置 Uniforms、Textures、State
   e. 调用 bgfx::submit(viewId, program, depth)
6. bgfx::frame()  ← 真正提交 GPU 并交换缓冲
```

**关键点**：`bgfx::submit` 只是记录命令，真正的 GPU 工作发生在 `bgfx::frame()` 时。这意味着可以在多个线程中并行调用 `submit`（bgfx API 是线程安全的）。

---

## 五、开发阶段规划（推荐执行顺序）

### 阶段一：基础框架搭建
- [ ] 集成 GLFW 窗口系统，初始化 bgfx（先以 OpenGL 后端跑通）。
- [ ] 实现基础的 clear screen 和视口管理。
- [ ] 建立 CMake 构建系统，集成 bgfx 作为子模块或外部依赖。
- [ ] 编写 Shader 编译脚本（调用 bgfx 的 shaderc）。

### 阶段二：核心渲染能力
- [ ] 封装 Vertex/Index Buffer、Shader、Program、Texture、Uniform。
- [ ] 编写基础 Shader（顶点颜色、Unlit、基础 Phong/Blinn 光照）。
- [ ] 实现 Mesh 加载（从简单几何体：立方体、球体开始）。
- [ ] 实现相机控制器（Orbit / FPS）。
- [ ] 实现基础场景图和 Transform 层级。

### 阶段三：光照与材质
- [ ] 支持多光源（Directional, Point, Spot）。
- [ ] 实现 Standard PBR Shader（Metallic-Roughness 工作流）。
- [ ] 实现基础阴影映射（Shadow Map）。
- [ ] 材质系统支持纹理采样（Albedo、Normal、Roughness/Metallic/AO）。

### 阶段四：高级渲染
- [ ] 实现延迟渲染管线（G-Buffer + Lighting Pass）。
- [ ] 实现基础后处理（Bloom、Tone Mapping、Gamma Correction）。
- [ ] 支持 Skybox 和 Cube Map。
- [ ] HDR 渲染管线（16F/32F Frame Buffer）。

### 阶段五：Vulkan 与优化
- [ ] 切换到 Vulkan 后端进行验证和调试。
- [ ] 处理 Vulkan 特定的限制（如 Shader Push Constants 替代部分 Uniform，Buffer 对齐要求——bgfx 内部已处理大部分）。
- [ ] 多线程渲染优化（worker threads 录制 command buffer）。
- [ ] 性能分析与调优。

---

## 六、关键技术决策建议

1. **构建系统**：推荐 **CMake**。bgfx 官方使用 GENie，但 CMake 更通用。可以用 `bgfx.cmake` 这个社区维护的 CMake 封装仓库。
2. **数学库**：推荐 **glm**（OpenGL Mathematics），广泛使用的头文件数学库，注意使用 `glm::perspectiveLH_ZO` 适配 bgfx 的 `[0,1] Z`。
3. **模型加载**：推荐 **tinygltf** + **cgltf** 用于 GLTF 2.0（现代 PBR 工作流的标准格式）。
4. **UI**：集成 **Dear ImGui**，bgfx 官方示例中有 ImGui 的集成代码可以参考。
5. **窗口库**：推荐 **GLFW3**，轻量，跨平台。

---

## 七、后续行动（需用户确认）

如需进入实际开发（施工），建议按以下顺序启动：

1. **搭建 CMake 工程骨架**：创建 `CMakeLists.txt`，链接 bgfx 与 GLFW。
2. **创建最小可运行程序**：打开窗口，清屏为指定颜色，验证 bgfx + OpenGL 后端。
3. **建立 Shader 编译工作流**：编写 `.sc`（bgfx shading language）文件，配置自动编译脚本。

请在确认后开始施工。
