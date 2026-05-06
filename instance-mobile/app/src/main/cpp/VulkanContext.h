#pragma once

#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#include <android/native_window.h>
#include <vector>
#include <string>

// 日志宏（必须在 VK_CHECK 之前定义）
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  "InstanceTest", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "InstanceTest", __VA_ARGS__)

// 统一的错误检查宏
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
    void init(ANativeWindow* window);
    void destroy();

    // ── 工具函数 ──
    uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props);
    void     createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                          VkMemoryPropertyFlags memProps,
                          VkBuffer& buffer, VkDeviceMemory& memory);

    // ── 能力报告 ──
    void printCapabilities();

private:
    void createInstance();
    void pickPhysicalDevice();
    void createLogicalDevice();
    void createSurface(ANativeWindow* window);
    void createSwapchain();
    void createRenderPass();
    void createFramebuffers();
    void createSyncObjects();
    void createCommandPool();
    void createQueryPool();
};
