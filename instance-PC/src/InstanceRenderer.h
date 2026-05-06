#pragma once

#include "VulkanContext.h"
#include <vector>
#include <chrono>

// ══════════════════════════════════════════════════════════
// 模式开关：改这一行重新编译即可切换测试模式
//   0 = SSBO 模式（readonly buffer，HISM 改造目标）
//   1 = Texture 模式（sampler2D，模拟 UE InstanceDataTexture）
// ══════════════════════════════════════════════════════════
#define USE_TEXTURE_MODE 0

// ══════════════════════════════════════════════════════════
// 网格开关：改这一行重新编译即可切换测试网格
//   0 = Cube 网格（12 三角/实例，10000实例，总 120K 三角）
//   1 = UV 球体（256 三角/实例，10000实例，总 2560K 三角）
// ══════════════════════════════════════════════════════════
#define USE_SPHERE_MESH 1

// 实例数量：10000 个实例 × 64字节 = 640KB，远超 UBO 16KB 限制
// 每实例网格：UV球 16×8 = 256 三角，总计 2.56M 三角，贴近 UE 植被实例化场景
static constexpr uint32_t INSTANCE_COUNT = 10000;

// Push Constant 结构（ViewProj 矩阵）
struct PushConstants {
    float viewProj[16];
};

class InstanceRenderer {
public:
    void init(VulkanContext* ctx, const char* shaderDir);
    void drawFrame();
    void destroy();

private:
    VulkanContext*  ctx = nullptr;
    std::string     shaderDir;

    // ---- SSBO 模式（USE_TEXTURE_MODE == 0）----
    VkBuffer        ssboBuffer = VK_NULL_HANDLE;
    VkDeviceMemory  ssboMemory = VK_NULL_HANDLE;

    // ---- Texture 模式（USE_TEXTURE_MODE == 1）----
    // 纹理布局：宽=4（每 mat4 占 4 texel），高=INSTANCE_COUNT
    // 格式：VK_FORMAT_R32G32B32A32_SFLOAT
    VkImage         instanceImage       = VK_NULL_HANDLE;
    VkDeviceMemory  instanceImageMemory = VK_NULL_HANDLE;
    VkImageView     instanceImageView   = VK_NULL_HANDLE;
    VkSampler       instanceSampler     = VK_NULL_HANDLE;

    // ---- 顶点 / 索引 Buffer（一个简单的 cube）----
    VkBuffer        vertexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory  vertexMemory = VK_NULL_HANDLE;
    VkBuffer        indexBuffer  = VK_NULL_HANDLE;
    VkDeviceMemory  indexMemory  = VK_NULL_HANDLE;
    uint32_t        indexCount   = 0;

    // ---- Descriptor ----
    VkDescriptorSetLayout descriptorSetLayout = VK_NULL_HANDLE;
    VkDescriptorPool      descriptorPool      = VK_NULL_HANDLE;
    VkDescriptorSet       descriptorSet       = VK_NULL_HANDLE;

    // ---- Pipeline ----
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline       pipeline       = VK_NULL_HANDLE;

    // ---- CommandBuffer ----
    VkCommandBuffer  commandBuffer  = VK_NULL_HANDLE;

    // ---- FPS / 帧时间统计 ----
    using Clock     = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    TimePoint  fpsLastTime;
    uint32_t   fpsFrameCount = 0;
    uint64_t   totalFrames   = 0;

    // ---- GPU Timestamp 累积（每秒汇总输出真实 GPU 渲染耗时）----
    double     gpuTimeAccumMs = 0.0;
    uint32_t   gpuTimeSamples = 0;

    // ---- 方案B：vkQueueWaitIdle CPU 采样（timestampValidBits==0 时启用）----
    static constexpr uint32_t WAITIDLE_SAMPLE_INTERVAL = 100;
    uint32_t   waitIdleSampleCounter = 0;
    double     waitIdleLastMs        = 0.0;

    // ---- 私有方法 ----
    void createSSBO();
    void createInstanceTexture();
    void createMesh();
    void createDescriptors();
    void createPipeline();
    void createCommandBuffer();

    std::vector<uint8_t> loadSPIRV(const char* filename);
    VkShaderModule       createShaderModule(const std::vector<uint8_t>& code);
    void buildViewProjMatrix(float* out16, float time);
};
