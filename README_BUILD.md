# 实时渲染器构建指南

## 环境要求

- CMake 3.20+
- C++17 编译器（MSVC 2022、GCC 11+、Clang 11+）
- Git
- Windows: Visual Studio 2022 或 Build Tools

## 依赖库（自动下载）

项目使用 CMake FetchContent 自动下载以下依赖：

- **bgfx** - 跨平台图形 API 抽象层
- **bx** - 基础库
- **bimg** - 图像库
- **GLFW 3.4** - 窗口和输入管理
- **glm 1.0.1** - 数学库

## 构建步骤

### Windows (Visual Studio)

```bash
# 创建构建目录
mkdir build
cd build

# 生成 Visual Studio 项目
cmake .. -G "Visual Studio 17 2022" -A x64

# 编译
cmake --build . --config Release

# 运行
.\bin\Release\renderer.exe
```

### Windows (Ninja)

```bash
# 安装 Ninja 并添加到 PATH

mkdir build
cd build
cmake .. -G Ninja
cmake --build .
.\bin\renderer.exe
```

### Linux

```bash
mkdir build
cd build
cmake .. -G "Unix Makefiles"
cmake --build .
./bin/renderer
```

### macOS

```bash
mkdir build
cd build
cmake .. -G "Unix Makefiles"
cmake --build .
./bin/renderer
```

## Shader 编译

bgfx 使用预编译的 shader 二进制格式。使用 `shaderc` 工具编译：

```bash
# 进入 bgfx 目录
cd bgfx

# 编译 vertex shader
./shaderc -f ../shaders/vs_basic.sc -o ../build/shaders/vs_basic.bin \
    --type vertex --platform windows -i ./src

# 编译 fragment shader
./shaderc -f ../shaders/fs_basic.sc -o ../build/shaders/fs_basic.bin \
    --type fragment --platform windows -i ./src
```

## 项目结构

```
实时渲染器/
├── CMakeLists.txt      # 主构建配置
├── src/
│   └── main.cpp        # 入口程序
├── shaders/            # Shader 源码
│   ├── varying.def.sc  # Varying 定义
│   ├── vs_basic.sc     # 基础顶点着色器
│   └── fs_basic.sc     # 基础片段着色器
├── bgfx/               # bgfx 库（本地副本）
└── build/              # 构建输出目录
```

## 故障排除

### CMake 找不到

确保 CMake 已安装并添加到系统 PATH。

### 编译错误：找不到 bx/bimg

FetchContent 会在首次配置时自动下载依赖。确保网络连接正常。

### GLFW 链接错误

确保没有其他 GLFW 版本冲突。项目使用 FetchContent 下载的版本。

## 下一步

1. 验证清屏功能正常运行
2. 添加基础三角形绘制
3. 实现相机控制
4. 加载 3D 模型
