#include "VulkanContext.h"
#include <cassert>
#include <cstring>
#include <algorithm>

// ──────────────────────────────────────────────────────────
// 公开入口
// ──────────────────────────────────────────────────────────
void VulkanContext::init(HINSTANCE hInstance, HWND hwnd)
{
    createInstance();
    createSurface(hInstance, hwnd);
    pickPhysicalDevice();
    createLogicalDevice();
    createSwapchain();
    createRenderPass();
    createFramebuffers();
    createSyncObjects();
    createCommandPool();
    createQueryPool();
    printCapabilities();   // 初始化完成后立即输出能力报告
}

void VulkanContext::destroy()
{
    vkDeviceWaitIdle(device);

    vkDestroyQueryPool(device, timestampQueryPool, nullptr);
    vkDestroyCommandPool(device, commandPool, nullptr);
    vkDestroySemaphore(device, imageAvailableSemaphore, nullptr);
    vkDestroySemaphore(device, renderFinishedSemaphore, nullptr);
    vkDestroyFence(device, inFlightFence, nullptr);

    for (auto fb : framebuffers)        vkDestroyFramebuffer(device, fb, nullptr);
    for (auto iv : swapchainImageViews) vkDestroyImageView(device, iv, nullptr);

    vkDestroyRenderPass(device, renderPass, nullptr);
    vkDestroySwapchainKHR(device, swapchain, nullptr);
    vkDestroySurfaceKHR(instance, surface, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
}

// ──────────────────────────────────────────────────────────
// Swapchain 重建（窗口大小变化时调用）
// 只销毁/重建与尺寸相关的对象：framebuffers、imageviews、swapchain、renderpass
// SSBO / pipeline / descriptor 不受尺寸影响，保持不变
// ──────────────────────────────────────────────────────────
void VulkanContext::recreateSwapchain()
{
    // 最小化时 extent 为 0，等待窗口恢复后再重建
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps);
    if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0)
        return;

    vkDeviceWaitIdle(device);

    // 销毁旧对象
    for (auto fb : framebuffers)        vkDestroyFramebuffer(device, fb, nullptr);
    for (auto iv : swapchainImageViews) vkDestroyImageView(device, iv, nullptr);
    framebuffers.clear();
    swapchainImageViews.clear();
    swapchainImages.clear();
    vkDestroyRenderPass(device, renderPass, nullptr);
    vkDestroySwapchainKHR(device, swapchain, nullptr);

    // 用新尺寸重建
    createSwapchain();
    createRenderPass();
    createFramebuffers();

    LOGI("Swapchain recreated: %u x %u", swapchainExtent.width, swapchainExtent.height);
}

// ──────────────────────────────────────────────────────────
// 能力报告：重点输出 SSBO 相关限制（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::printCapabilities()
{
    uint32_t major = VK_API_VERSION_MAJOR(deviceProps.apiVersion);
    uint32_t minor = VK_API_VERSION_MINOR(deviceProps.apiVersion);
    uint32_t patch = VK_API_VERSION_PATCH(deviceProps.apiVersion);

    LOGI("=== Vulkan Device Capabilities ===");
    LOGI("Device Name  : %s", deviceProps.deviceName);
    LOGI("Device Type  : %s",
         deviceProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? "Integrated GPU" :
         deviceProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU   ? "Discrete GPU"   :
         deviceProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU    ? "Virtual GPU"    :
         deviceProps.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU            ? "CPU"            : "Other");
    LOGI("API Version  : %u.%u.%u", major, minor, patch);
    LOGI("Driver Version : %u.%u.%u",
         VK_API_VERSION_MAJOR(deviceProps.driverVersion),
         VK_API_VERSION_MINOR(deviceProps.driverVersion),
         VK_API_VERSION_PATCH(deviceProps.driverVersion));
    LOGI("Vendor ID    : 0x%X", deviceProps.vendorID);

    // ── SSBO 核心限制 ──
    LOGI("--- SSBO Limits ---");
    LOGI("maxStorageBufferRange   : %u bytes (%.0f MB)",
         deviceProps.limits.maxStorageBufferRange,
         deviceProps.limits.maxStorageBufferRange / (1024.0f * 1024.0f));
    LOGI("maxUniformBufferRange   : %u bytes (%.0f KB)  <- UBO bottleneck",
         deviceProps.limits.maxUniformBufferRange,
         deviceProps.limits.maxUniformBufferRange / 1024.0f);

    // ── SSBO Feature Flags（只读）──
    // VS 阶段只读 SSBO 是 HISM Instancing 改造的实际用途：
    //   Vertex Shader 通过 gl_InstanceIndex 从 SSBO 读取每实例 transform，不写入
    // shaderStorageBufferArrayDynamicIndexing：能否用 gl_InstanceIndex 动态索引 SSBO 数组
    //   → 这两个是 HISM 改造真正依赖的最低条件
    LOGI("--- SSBO Feature Flags (Read-Only Access) ---");
    LOGI("shaderStorageBufferArrayDynamicIndexing : %s",
         deviceFeatures.shaderStorageBufferArrayDynamicIndexing ? "YES" : "NO");

    // ── SSBO Feature Flags（可读可写 / Atomic，供参考）──
    // vertexPipelineStoresAndAtomics：VS 阶段能否对 SSBO 执行写入或原子操作
    //   → HISM 只读 transform，不需要此能力；GPU Skinning / GPU Culling 写回才需要
    LOGI("--- SSBO Feature Flags (Read-Write/Atomic, for reference) ---");
    LOGI("vertexPipelineStoresAndAtomics         : %s",
         deviceFeatures.vertexPipelineStoresAndAtomics ? "YES" : "NO");

    // ── 内存堆（了解手机是否 UMA，影响 SSBO 上传策略）──
    LOGI("--- Memory Heaps ---");
    VkPhysicalDeviceMemoryProperties memProps;
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memProps);
    for (uint32_t i = 0; i < memProps.memoryHeapCount; i++) {
        float sizeMB = memProps.memoryHeaps[i].size / (1024.0f * 1024.0f);
        bool isDeviceLocal = (memProps.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0;
        LOGI("  Heap[%u] : %.0f MB  %s", i, sizeMB, isDeviceLocal ? "[DEVICE_LOCAL]" : "[HOST]");
    }

    // ── 综合判断（仅基于只读指标）──
    // HISM 改造：VS 只读 SSBO 取实例 transform，不需要写入权限
    // 判断条件：ssboSizeOK + ssboDynIdx（动态索引）
    // vertexPipelineStoresAndAtomics 不纳入判断，不影响 HISM 可行性
    bool ssboSizeOK = (deviceProps.limits.maxStorageBufferRange >= 1 * 1024 * 1024);
    bool ssboDynIdx = (deviceFeatures.shaderStorageBufferArrayDynamicIndexing == VK_TRUE);
    LOGI("--- Test Result (Read-Only SSBO for HISM Instancing) ---");
    LOGI("SSBO buffer (>=1MB, ~16K instances)         : %s", ssboSizeOK ? "PASS" : "FAIL");
    LOGI("shaderStorageBufferArrayDynamicIndexing      : %s", ssboDynIdx ? "PASS" : "FAIL");
    LOGI("vertexPipelineStoresAndAtomics (write, ref)  : %s",
         deviceFeatures.vertexPipelineStoresAndAtomics ? "PASS" : "N/A (not required)");
    LOGI("Overall SSBO (read-only) support             : %s",
         (ssboSizeOK && ssboDynIdx)
         ? "PASS - SSBO read-only optimization applicable"
         : "FAIL - keep UBO fallback");
    LOGI("===================================");



    // ── GPU Timestamp 精度 ──
    LOGI("--- GPU Timestamp ---");
    if (timestampValidBits == 0) {
        LOGI("timestampValidBits : 0 -> GPU Timestamp NOT supported on this queue");
        LOGI("GPU-RenderTime fallback: WaitIdle sampling every 100 frames (see InstanceRenderer)");
        LOGI("For accurate GPU time use platform profiler (e.g. Android Profiler / RenderDoc)");
    } else {
        LOGI("timestampValidBits : %u", timestampValidBits);
        LOGI("timestampPeriod    : %g ns/tick", (double)deviceProps.limits.timestampPeriod);
    }
    LOGI("Timestamp query pool created with %u slots", TIMESTAMP_COUNT);
}

// ──────────────────────────────────────────────────────────
// Instance（PC 版：替换 android_surface → win32_surface）
// ──────────────────────────────────────────────────────────
void VulkanContext::createInstance()
{
    VkApplicationInfo appInfo{};
    appInfo.sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName   = "InstanceTest";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName        = "None";
    appInfo.apiVersion         = VK_API_VERSION_1_0;

    // PC 版：使用 Win32 surface 扩展
    const char* extensions[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
    };

    VkInstanceCreateInfo ci{};
    ci.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo        = &appInfo;
    ci.enabledExtensionCount   = 2;
    ci.ppEnabledExtensionNames = extensions;

    VK_CHECK(vkCreateInstance(&ci, nullptr, &instance));
    LOGI("Vulkan instance created.");
}

// ──────────────────────────────────────────────────────────
// Surface（PC 版：Win32 surface）
// ──────────────────────────────────────────────────────────
void VulkanContext::createSurface(HINSTANCE hInstance, HWND hwnd)
{
    VkWin32SurfaceCreateInfoKHR ci{};
    ci.sType     = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    ci.hinstance = hInstance;
    ci.hwnd      = hwnd;
    VK_CHECK(vkCreateWin32SurfaceKHR(instance, &ci, nullptr, &surface));
    LOGI("Win32 surface created.");
}

// ──────────────────────────────────────────────────────────
// PhysicalDevice：选第一个支持 Vulkan 的 GPU
// （与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::pickPhysicalDevice()
{
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    assert(count > 0 && "No Vulkan physical device found!");

    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance, &count, devices.data());
    physicalDevice = devices[0];   // 选第一个 GPU

    vkGetPhysicalDeviceProperties(physicalDevice, &deviceProps);
    vkGetPhysicalDeviceFeatures(physicalDevice, &deviceFeatures);

    // 找到支持图形 + present 的 queue family
    uint32_t qfCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &qfCount, nullptr);
    std::vector<VkQueueFamilyProperties> qfProps(qfCount);
    vkGetPhysicalDeviceQueueFamilyProperties(physicalDevice, &qfCount, qfProps.data());

    for (uint32_t i = 0; i < qfCount; i++) {
        if (qfProps[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
            VkBool32 presentSupport = false;
            vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice, i, surface, &presentSupport);
            if (presentSupport) {
                graphicsFamily     = i;
                timestampValidBits = qfProps[i].timestampValidBits;  // 0 = 不支持 Timestamp
                break;
            }
        }
    }
}

// ──────────────────────────────────────────────────────────
// Logical Device（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createLogicalDevice()
{
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{};
    qci.sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = graphicsFamily;
    qci.queueCount       = 1;
    qci.pQueuePriorities = &priority;

    const char* devExtensions[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };

    VkDeviceCreateInfo ci{};
    ci.sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    ci.queueCreateInfoCount    = 1;
    ci.pQueueCreateInfos       = &qci;
    ci.enabledExtensionCount   = 1;
    ci.ppEnabledExtensionNames = devExtensions;
    // 不需要额外开启 features，SSBO 是 Vulkan 1.0 核心能力

    VK_CHECK(vkCreateDevice(physicalDevice, &ci, nullptr, &device));
    vkGetDeviceQueue(device, graphicsFamily, 0, &graphicsQueue);
}

// ──────────────────────────────────────────────────────────
// Swapchain（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createSwapchain()
{
    // 查询 surface 能力
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps);

    // 选 surface format（优先 BGRA8_UNORM + SRGB_NONLINEAR）
    uint32_t fmtCount;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &fmtCount, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(fmtCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice, surface, &fmtCount, formats.data());

    VkSurfaceFormatKHR chosen = formats[0];
    for (auto& f : formats) {
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f;
            break;
        }
    }
    swapchainFormat = chosen.format;

    // PC 上部分驱动会将 currentExtent 设为 {0xFFFFFFFF, 0xFFFFFFFF}
    // 表示由应用自行决定大小，需要 clamp 到 surface 支持的范围内
    if (caps.currentExtent.width != 0xFFFFFFFF) {
        swapchainExtent = caps.currentExtent;
    } else {
        swapchainExtent.width  = std::max(caps.minImageExtent.width,
                                  std::min(caps.maxImageExtent.width,  1280u));
        swapchainExtent.height = std::max(caps.minImageExtent.height,
                                  std::min(caps.maxImageExtent.height, 720u));
    }

    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount)
        imageCount = caps.maxImageCount;

    // 选 compositeAlpha：优先用 OPAQUE，不支持再用 INHERIT
    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR))
        compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;

    VkSwapchainCreateInfoKHR ci{};
    ci.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    ci.surface          = surface;
    ci.minImageCount    = imageCount;
    ci.imageFormat      = chosen.format;
    ci.imageColorSpace  = chosen.colorSpace;
    ci.imageExtent      = swapchainExtent;
    ci.imageArrayLayers = 1;
    ci.imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform     = caps.currentTransform;
    ci.compositeAlpha   = compositeAlpha;
    ci.presentMode      = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped          = VK_TRUE;

    VK_CHECK(vkCreateSwapchainKHR(device, &ci, nullptr, &swapchain));

    // 获取 swapchain images
    vkGetSwapchainImagesKHR(device, swapchain, &imageCount, nullptr);
    swapchainImages.resize(imageCount);
    vkGetSwapchainImagesKHR(device, swapchain, &imageCount, swapchainImages.data());

    // 创建 ImageViews
    swapchainImageViews.resize(imageCount);
    for (uint32_t i = 0; i < imageCount; i++) {
        VkImageViewCreateInfo ivci{};
        ivci.sType                           = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image                           = swapchainImages[i];
        ivci.viewType                        = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format                          = swapchainFormat;
        ivci.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
        ivci.subresourceRange.baseMipLevel   = 0;
        ivci.subresourceRange.levelCount     = 1;
        ivci.subresourceRange.baseArrayLayer = 0;
        ivci.subresourceRange.layerCount     = 1;
        VK_CHECK(vkCreateImageView(device, &ivci, nullptr, &swapchainImageViews[i]));
    }
}

// ──────────────────────────────────────────────────────────
// RenderPass：单 color attachment，layout PRESENT_SRC
// （与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createRenderPass()
{
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format         = swapchainFormat;
    colorAttachment.samples        = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp        = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout    = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorRef{};
    colorRef.attachment = 0;
    colorRef.layout     = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint    = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments    = &colorRef;

    VkSubpassDependency dep{};
    dep.srcSubpass    = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass    = 0;
    dep.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.srcAccessMask = 0;
    dep.dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo ci{};
    ci.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    ci.attachmentCount = 1;
    ci.pAttachments    = &colorAttachment;
    ci.subpassCount    = 1;
    ci.pSubpasses      = &subpass;
    ci.dependencyCount = 1;
    ci.pDependencies   = &dep;

    VK_CHECK(vkCreateRenderPass(device, &ci, nullptr, &renderPass));
}

// ──────────────────────────────────────────────────────────
// Framebuffers（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createFramebuffers()
{
    framebuffers.resize(swapchainImageViews.size());
    for (size_t i = 0; i < swapchainImageViews.size(); i++) {
        VkFramebufferCreateInfo ci{};
        ci.sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        ci.renderPass      = renderPass;
        ci.attachmentCount = 1;
        ci.pAttachments    = &swapchainImageViews[i];
        ci.width           = swapchainExtent.width;
        ci.height          = swapchainExtent.height;
        ci.layers          = 1;
        VK_CHECK(vkCreateFramebuffer(device, &ci, nullptr, &framebuffers[i]));
    }
}

// ──────────────────────────────────────────────────────────
// 同步对象（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createSyncObjects()
{
    VkSemaphoreCreateInfo sci{ VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo     fci{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    VK_CHECK(vkCreateSemaphore(device, &sci, nullptr, &imageAvailableSemaphore));
    VK_CHECK(vkCreateSemaphore(device, &sci, nullptr, &renderFinishedSemaphore));
    VK_CHECK(vkCreateFence(device, &fci, nullptr, &inFlightFence));
}

// ──────────────────────────────────────────────────────────
// CommandPool（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createCommandPool()
{
    VkCommandPoolCreateInfo ci{};
    ci.sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    ci.flags            = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    ci.queueFamilyIndex = graphicsFamily;
    VK_CHECK(vkCreateCommandPool(device, &ci, nullptr, &commandPool));
}

// ──────────────────────────────────────────────────────────
// QueryPool：GPU Timestamp 计时
//   slot 0 = 帧开始（BeginRenderPass 之前）
//   slot 1 = 帧结束（EndRenderPass 之后）
// ──────────────────────────────────────────────────────────
void VulkanContext::createQueryPool()
{
    VkQueryPoolCreateInfo ci{};
    ci.sType      = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    ci.queryType  = VK_QUERY_TYPE_TIMESTAMP;
    ci.queryCount = TIMESTAMP_COUNT;
    VK_CHECK(vkCreateQueryPool(device, &ci, nullptr, &timestampQueryPool));
}

// ──────────────────────────────────────────────────────────
// 工具：找合适的内存类型（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
uint32_t VulkanContext::findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags props)
{
    VkPhysicalDeviceMemoryProperties memProps;
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memProps);
    for (uint32_t i = 0; i < memProps.memoryTypeCount; i++) {
        if ((typeFilter & (1 << i)) &&
            (memProps.memoryTypes[i].propertyFlags & props) == props) {
            return i;
        }
    }
    assert(false && "No suitable memory type found!");
    return 0;
}

// ──────────────────────────────────────────────────────────
// 工具：创建 VkBuffer + VkDeviceMemory（与 mobile 完全一致）
// ──────────────────────────────────────────────────────────
void VulkanContext::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                  VkMemoryPropertyFlags memProps,
                                  VkBuffer& buffer, VkDeviceMemory& memory)
{
    VkBufferCreateInfo ci{};
    ci.sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    ci.size        = size;
    ci.usage       = usage;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VK_CHECK(vkCreateBuffer(device, &ci, nullptr, &buffer));

    VkMemoryRequirements memReq;
    vkGetBufferMemoryRequirements(device, buffer, &memReq);

    VkMemoryAllocateInfo ai{};
    ai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ai.allocationSize  = memReq.size;
    ai.memoryTypeIndex = findMemoryType(memReq.memoryTypeBits, memProps);
    VK_CHECK(vkAllocateMemory(device, &ai, nullptr, &memory));
    VK_CHECK(vkBindBufferMemory(device, buffer, memory, 0));
}
