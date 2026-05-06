# Vulkan 实例数据传输方案对比验证（手机端）

## 项目目标

验证并对比两种替代 UBO 的实例数据传输方案在目标手机上的可行性与 GPU 性能差异：

- **SSBO**：`readonly buffer`，Vulkan 1.0 核心能力
- **Texture**：`sampler2D RGBA32F`，模拟 UE InstanceDataTexture 做法

UE HISM 手机端使用 UBO 存储每实例 transform，UE 内 UBO 上限约 16KB（~64 实例），大量实例被迫拆分 batch，draw call 数量爆炸。两种方案均可突破此限制，本项目通过实机测试确定推荐方案。

**测试结论：推荐 Texture 方案。** 详见 [result.md](./result.md)。

---

## 模式开关

`app/src/main/cpp/SSBORenderer.h` 顶部两个宏，改完重新编译即可：

```cpp
// 0 = SSBO 模式，1 = Texture 模式
#define USE_TEXTURE_MODE 1

// 0 = Cube（12 三角/实例，120K 总），1 = UV 球体（256 三角/实例，2560K 总）
#define USE_SPHERE_MESH 0
```

---

## 项目结构

```
ssbo-mobile/
├── README.md
├── result.md                             # 双设备测试报告
├── compile_shaders.bat                   # 编译 .vert/.frag → .spv
└── app/src/main/
    ├── AndroidManifest.xml
    ├── assets/shaders/
    │   ├── instance.vert / .spv          # SSBO 模式顶点着色器
    │   ├── instance_tex.vert / .spv      # Texture 模式顶点着色器
    │   └── instance.frag / .spv          # 片段着色器（两模式共用）
    └── cpp/
        ├── main.cpp                      # android_main + ALooper 事件循环
        ├── VulkanContext.h/cpp           # Vulkan 环境初始化 + SSBO 能力查询
        └── SSBORenderer.h/cpp            # 核心渲染器
```

> 代码内部类名仍为 `SSBORenderer`，文件夹名保持 `ssbo-mobile` 不变，后续可按需重命名。

---

## 各模块说明

### `VulkanContext`

初始化顺序：`createInstance → createSurface → pickPhysicalDevice → createLogicalDevice → createSwapchain → createRenderPass → createFramebuffers → createSyncObjects → createCommandPool → createQueryPool → printCapabilities()`

`printCapabilities` 输出 SSBO 能力报告，末行给出综合判断。

### `SSBORenderer`

`init` 阶段：数据上传（SSBO 或 Texture）→ 网格上传（Cube 或 Sphere）→ Descriptor → Pipeline → CommandBuffer

`drawFrame`：WaitForFences → AcquireNextImage → 录制 CommandBuffer → QueueSubmit → Present → FPS/GPU 耗时统计

GPU 计时：
- **方案 A**（`timestampValidBits > 0`）：GPU Timestamp，精确
- **方案 B**（`timestampValidBits = 0`，Mali 常见）：每 100 帧 WaitIdle CPU 采样（仅供参考，精确数据需用 Android Profiler → System Trace → GPU completion 泳道）

---

## 环境配置

| 配置项 | 值 |
|--|--|
| Android minSdk | 26 |
| NDK | 30.0.14904198 |
| CMake | 4.1.2 |
| AGP | 8.13.2 |
| Gradle Wrapper | 8.13 |

## 上手步骤

1. 安装 Android Studio、NDK 30、Vulkan SDK
2. 双击运行 `compile_shaders.bat` 编译 Shader
3. 手机开启 USB 调试，Android Studio 点 ▶ Run

## 常见问题

**APK 闪退** → 先运行 `compile_shaders.bat`，确认三个 `.spv` 文件存在  
**Gradle 同步失败** → 确认 AGP 8.13.x 对应 Gradle Wrapper 8.13+  
**INSTALL_FAILED_NO_MATCHING_ABIS** → 检查 `build.gradle` 未限制 `abiFilters`
