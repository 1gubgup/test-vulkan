# Vulkan 实例数据传输方案对比验证（PC 端）

## 项目目标

本项目是 `ssbo-mobile` 的 PC 移植版，用于在没有真机时在电脑上验证渲染逻辑正确性。两端渲染逻辑（`SSBORenderer`）和 Shader 完全一致，仅平台层不同。

**测试结论：推荐 Texture 方案。** 详见 `ssbo-mobile/result.md`。

---

## 与 ssbo-mobile 的平台差异

| 模块 | mobile（Android） | PC（Win32） |
|--|--|--|
| 窗口系统 | `ANativeWindow` / NativeActivity | Win32 `HWND` + `WinMain` |
| Vulkan Surface | `VK_KHR_android_surface` | `VK_KHR_win32_surface` |
| 日志 | `__android_log_print` → Logcat | `printf` + `OutputDebugStringA` |
| Shader 加载 | `AAssetManager` 读 assets | `fopen` 读文件系统 |
| Swapchain 重建 | 不需要 | 窗口缩放 / 最小化自动重建 |
| **渲染逻辑 / Shader** | **完全一致** | **完全一致** |

---

## 模式开关

`src/SSBORenderer.h` 顶部两个宏，改完重新编译即可：

```cpp
// 0 = SSBO 模式，1 = Texture 模式
#define USE_TEXTURE_MODE 1

// 0 = Cube（12 三角/实例，120K 总），1 = UV 球体（256 三角/实例，2560K 总）
#define USE_SPHERE_MESH 1
```

---

## 项目结构

```
ssbo-PC/
├── README.md
├── CMakeLists.txt
├── compile_shaders.bat
├── shaders/
│   ├── instance.vert / .spv
│   ├── instance_tex.vert / .spv
│   └── instance.frag / .spv
└── src/
    ├── main.cpp
    ├── VulkanContext.h/cpp
    └── SSBORenderer.h/cpp
```

---

## 环境要求

| 工具 | 要求 |
|--|--|
| CMake | ≥ 3.22 |
| C++ 编译器 | MSVC 2019+ |
| Vulkan SDK | https://vulkan.lunarg.com/sdk/home |

## 构建步骤

```bat
# 1. 编译 Shader（可选，已有预编译 spv）
双击 compile_shaders.bat

# 2. CMake 构建
cd d:\test-vulkan\ssbo-PC
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release

# 3. 运行 build\Release\ssbo_test.exe
# 渲染窗口：1280×720，支持拖拽缩放
# 按 ESC 退出
```

也可直接用 Visual Studio / CLion 打开 `CMakeLists.txt`，CMake POST_BUILD 会自动将 `shaders/` 拷贝到 exe 旁。
