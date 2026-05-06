#pragma once

// ──────────────────────────────────────────────────────────
// PC 平台头文件（替换 Android 专用头）
// ──────────────────────────────────────────────────────────
#define VK_USE_PLATFORM_WIN32_KHR
#define NOMINMAX          // 阻止 windows.h 定义 min/max 宏，保护 std::max/std::min
#include <vulkan/vulkan.h>
#include <windows.h>
#include <vector>
#include <string>
#include <cstdio>
#include <cstdarg>

// ──────────────────────────────────────────────────────────
// 日志宏：PC 上用 printf + OutputDebugStringA
// static inline 避免多个 .cpp include 时产生重复符号
// ──────────────────────────────────────────────────────────
static inline void _log(const char* tag, const char* fmt, ...)
{
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    printf("[%s] %s\n", tag, buf);
    fflush(stdout);

    char dbg[1100];
    snprintf(dbg, sizeof(dbg), "[%s] %s\n", tag, buf);
    OutputDebugStringA(dbg);
}

#define LOGI(...) _log("InstanceTest", __VA_ARGS__)
#define LOGE(...) _log("InstanceTest-ERR", __VA_ARGS__)

// 统一的错误检查宏（必须在 LOGE 定义之后）
#define VK_CHECK(expr) \
    do { \
        VkResult _res = (expr); \
        if (_res != VK_SUCCESS) { \
            LOGE("Vulkan error %d at %s:%d", _res, __FILE__, __LINE__); \
            abort(); \
        } \
    } while(0)

// ──────────────────────────────────────────────────────────
// VulkanContext
// 负责：Instance / PhysicalDevice / Device / Queue /
//        Surface / Swapchain / RenderPass
// ──────────────────────────────────────────────────────────
struct VulkanContext {

    // ---- 核心对象 ----
    VkInstance               instance        = VK_NULL_HANDLE;
    VkPhysicalDevice         physicalDevice  = VK_NULL_HANDLE;
    VkDevice                 device          = VK_NULL_HANDLE;
    VkQueue                  graphicsQueue   = VK_NULL_HANDLE;
    uint32_t                 graphicsFamily  = 0;

    // ---- Surface & Swapchain ----
    VkSurfaceKHR             surface         = VK_NULL_HANDLE;
    VkSwapchainKHR           swapchain       = VK_NULL_HANDLE;
    VkFormat                 swapchainFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D               swapchainExtent = {};
    std::vector<VkImage>     swapchainImages;
    std::vector<VkImageView> swapchainImageViews;

    // ---- RenderPass & Framebuffers ----
    VkRenderPass             renderPass      = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> framebuffers;

    // ---- 同步 ----
    VkSemaphore              imageAvailableSemaphore = VK_NULL_HANDLE;
    VkSemaphore              renderFinishedSemaphore = VK_NULL_HANDLE;
    VkFence                  inFlightFence           = VK_NULL_HANDLE;

    // ---- CommandPool ----
    VkCommandPool            commandPool     = VK_NULL_HANDLE;

    // ---- GPU Timestamp Query Pool ----
    // slot 0 = 帧渲染开始（BeginRenderPass 前）
    // slot 1 = 帧渲染结束（EndRenderPass 后）
    static constexpr uint32_t TIMESTAMP_COUNT = 2;
    VkQueryPool              timestampQueryPool  = VK_NULL_HANDLE;
    uint32_t                 timestampValidBits  = 0;   // 0 = 该队列不支持 Timestamp

    // ---- 设备能力（查询结果）----
    VkPhysicalDeviceProperties   deviceProps   = {};
    VkPhysicalDeviceFeatures     deviceFeatures = {};

    // ── 初始化 / 销毁 ──
    // PC 版：传入 Win32 HINSTANCE + HWND
    void init(HINSTANCE hInstance, HWND hwnd);
    void destroy();

    // ── 工具函数 ──
    uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props);
    void     createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                          VkMemoryPropertyFlags memProps,
                          VkBuffer& buffer, VkDeviceMemory& memory);

    // ── Swapchain 重建（窗口大小变化时调用）──
    void recreateSwapchain();

    // ── 能力报告 ──
    void printCapabilities();

private:
    void createInstance();
    void pickPhysicalDevice();
    void createLogicalDevice();
    void createSurface(HINSTANCE hInstance, HWND hwnd);   // PC: Win32 surface
    void createSwapchain();
    void createRenderPass();
    void createFramebuffers();
    void createSyncObjects();
    void createCommandPool();
    void createQueryPool();
};
