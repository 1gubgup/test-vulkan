#include "InstanceRenderer.h"
#include <android/asset_manager.h>
#include <cstring>
#include <cmath>
#include <cassert>

// ──────────────────────────────────────────────────────────
// UV 球体几何数据（局部空间，半径 0.04，中心在原点）
// 16 经度段 × 8 纬度段：153 顶点，768 索引（256 三角形）
// 比 cube（12 三角形）多约 21 倍，贴近 UE 植被实例化场景
// ──────────────────────────────────────────────────────────
static constexpr int   SPHERE_STACKS  = 8;
static constexpr int   SPHERE_SLICES  = 16;
static constexpr float SPHERE_RADIUS  = 0.04f;

static float    SPHERE_VERTICES[(SPHERE_STACKS+1) * (SPHERE_SLICES+1) * 3];
static uint16_t SPHERE_INDICES [SPHERE_STACKS * SPHERE_SLICES * 6];
static bool     s_sphereGenerated = false;

static void generateSphere()
{
    if (s_sphereGenerated) return;
    s_sphereGenerated = true;

    int vi = 0;
    for (int st = 0; st <= SPHERE_STACKS; st++) {
        float phi = (float)M_PI * st / SPHERE_STACKS;
        float y   = SPHERE_RADIUS * cosf(phi);
        float r   = SPHERE_RADIUS * sinf(phi);
        for (int sl = 0; sl <= SPHERE_SLICES; sl++) {
            float theta = 2.0f * (float)M_PI * sl / SPHERE_SLICES;
            SPHERE_VERTICES[vi++] = r * cosf(theta);
            SPHERE_VERTICES[vi++] = y;
            SPHERE_VERTICES[vi++] = r * sinf(theta);
        }
    }

    int ii = 0;
    for (int st = 0; st < SPHERE_STACKS; st++) {
        for (int sl = 0; sl < SPHERE_SLICES; sl++) {
            uint16_t a = (uint16_t)( st      * (SPHERE_SLICES+1) + sl   );
            uint16_t b = (uint16_t)( st      * (SPHERE_SLICES+1) + sl+1 );
            uint16_t c = (uint16_t)((st+1)   * (SPHERE_SLICES+1) + sl   );
            uint16_t d = (uint16_t)((st+1)   * (SPHERE_SLICES+1) + sl+1 );
            SPHERE_INDICES[ii++] = a; SPHERE_INDICES[ii++] = b; SPHERE_INDICES[ii++] = c;
            SPHERE_INDICES[ii++] = b; SPHERE_INDICES[ii++] = d; SPHERE_INDICES[ii++] = c;
        }
    }
}

// ──────────────────────────────────────────────────────────
// Cube 几何数据（局部空间，半边长 0.04，中心在原点）
// 6 面 × 2 三角 = 12 三角形，24 顶点，36 索引
// ──────────────────────────────────────────────────────────
static constexpr float H = 0.04f; // 半边长

// 24 个顶点（每面 4 个，避免法线/索引复用问题，这里仅需位置）
static const float CUBE_VERTICES[24 * 3] = {
    // +Z 面
    -H,-H, H,  H,-H, H,  H, H, H, -H, H, H,
    // -Z 面
     H,-H,-H, -H,-H,-H, -H, H,-H,  H, H,-H,
    // +X 面
     H,-H, H,  H,-H,-H,  H, H,-H,  H, H, H,
    // -X 面
    -H,-H,-H, -H,-H, H, -H, H, H, -H, H,-H,
    // +Y 面
    -H, H, H,  H, H, H,  H, H,-H, -H, H,-H,
    // -Y 面
    -H,-H,-H,  H,-H,-H,  H,-H, H, -H,-H, H,
};

// 36 个索引（每面 2 三角 × 3 顶点）
static const uint16_t CUBE_INDICES[36] = {
     0, 1, 2,  0, 2, 3,   // +Z
     4, 5, 6,  4, 6, 7,   // -Z
     8, 9,10,  8,10,11,   // +X
    12,13,14, 12,14,15,   // -X
    16,17,18, 16,18,19,   // +Y
    20,21,22, 20,22,23,   // -Y
};

// ──────────────────────────────────────────────────────────
// 简易矩阵工具（列主序，与 GLSL/Vulkan 约定一致）
// 列主序：m[col*4 + row]，即 m[0..3]=第0列, m[4..7]=第1列...
// ──────────────────────────────────────────────────────────
static void mat4Identity(float* m) {
    memset(m, 0, 64);
    m[0]=m[5]=m[10]=m[15]=1.0f;
}

// 列主序矩阵乘法：out = a * b
static void mat4Mul(float* out, const float* a, const float* b) {
    float tmp[16] = {};
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++)
            for (int k = 0; k < 4; k++)
                tmp[col*4+row] += a[k*4+row] * b[col*4+k];
    memcpy(out, tmp, 64);
}

// 列主序平移矩阵：平移量在第3列 (m[12],m[13],m[14])
static void mat4Translate(float* m, float x, float y, float z) {
    mat4Identity(m);
    m[12]=x; m[13]=y; m[14]=z;
}

// 透视投影（列主序，Vulkan NDC Y 翻转，[0,1] 深度）
static void mat4Perspective(float* m, float fovY, float aspect, float zNear, float zFar) {
    memset(m, 0, 64);
    float tanHalf = tanf(fovY * 0.5f);
    m[0]  =  1.0f / (aspect * tanHalf);
    m[5]  = -1.0f / tanHalf;   // Vulkan NDC Y 朝下，翻转
    m[10] = zFar / (zNear - zFar);
    m[11] = -1.0f;
    m[14] = -(zFar * zNear) / (zFar - zNear);
}

// lookAt：eye=(0,0,eyeZ) 看向原点，up=(0,1,0)
static void mat4LookAt(float* m, float eyeZ) {
    mat4Identity(m);
    m[0]=1.0f; m[1]=0.0f; m[2]=0.0f;  m[3]=0.0f;
    m[4]=0.0f; m[5]=1.0f; m[6]=0.0f;  m[7]=0.0f;
    m[8]=0.0f; m[9]=0.0f; m[10]=1.0f; m[11]=0.0f;
    m[12]=0.0f; m[13]=0.0f; m[14]=-eyeZ; m[15]=1.0f;
}

// 辅助：获取单调时间（秒）
static double nowSec() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

// ──────────────────────────────────────────────────────────
// init
// ──────────────────────────────────────────────────────────
void InstanceRenderer::init(VulkanContext* context, AAssetManager* am)
{
    ctx      = context;
    assetMgr = am;

    double t0 = nowSec();
#if USE_TEXTURE_MODE
    createInstanceTexture();
#else
    createSSBO();
#endif
    double t1 = nowSec();
    createMesh();
    double t2 = nowSec();
    createDescriptors();
    double t3 = nowSec();
    createPipeline();
    double t4 = nowSec();
    createCommandBuffer();
    double t5 = nowSec();

    uint32_t trisPerInstance = indexCount / 3;
    LOGI("=== InstanceRenderer Init ===");
#if USE_TEXTURE_MODE
    uint32_t texBytes = 4 * INSTANCE_COUNT * 16;
    LOGI("Mode            : TEXTURE (sampler2D, 4 x %u RGBA32F)", INSTANCE_COUNT);
    LOGI("Texture size    : %.1f KB (%u bytes)", texBytes / 1024.0f, texBytes);
#else
    LOGI("Mode            : SSBO (readonly buffer)");
    LOGI("SSBO size       : %.1f KB (%u bytes)",
         INSTANCE_COUNT * 64.0f / 1024.0f, INSTANCE_COUNT * 64u);
#endif
#if USE_SPHERE_MESH
    LOGI("Mesh            : UV Sphere (16x8, 256 tris/inst)");
#else
    LOGI("Mesh            : Cube (12 tris/inst)");
#endif
    LOGI("Instance count  : %u", INSTANCE_COUNT);
    LOGI("Triangles/inst  : %u  Total: %u (%.0f K)",
         trisPerInstance, INSTANCE_COUNT * trisPerInstance,
         INSTANCE_COUNT * trisPerInstance / 1000.0f);
    LOGI("Swapchain size  : %u x %u",
         ctx->swapchainExtent.width, ctx->swapchainExtent.height);
    LOGI("--- Init Timing ---");
#if USE_TEXTURE_MODE
    LOGI("  Tex upload    : %.2f ms", (t1-t0)*1000.0);
#else
    LOGI("  SSBO upload   : %.2f ms", (t1-t0)*1000.0);
#endif
    LOGI("  Mesh upload   : %.2f ms", (t2-t1)*1000.0);
    LOGI("  Descriptors   : %.2f ms", (t3-t2)*1000.0);
    LOGI("  Pipeline      : %.2f ms", (t4-t3)*1000.0);
    LOGI("  CmdBuffer     : %.2f ms", (t5-t4)*1000.0);
    LOGI("  Total init    : %.2f ms", (t5-t0)*1000.0);
    LOGI("========================");

    fpsLastTimeSec = nowSec();
    fpsFrameCount  = 0;
    totalFrames    = 0;
}

// ──────────────────────────────────────────────────────────
// 创建 SSBO，并写入 10000 个实例的 transform 矩阵
// 实例排列成 100×100 的网格，间距 0.12
// ──────────────────────────────────────────────────────────
void InstanceRenderer::createSSBO()
{
    constexpr VkDeviceSize ssboSize = INSTANCE_COUNT * sizeof(float) * 16; // 每实例 64字节

    VkBuffer       stagingBuf;
    VkDeviceMemory stagingMem;
    ctx->createBuffer(ssboSize,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      stagingBuf, stagingMem);

    float* data;
    vkMapMemory(ctx->device, stagingMem, 0, ssboSize, 0, (void**)&data);

    const int GRID      = 100;
    const float SPACING = 0.12f;
    const float OFFSET  = -(GRID * SPACING * 0.5f);

    for (int i = 0; i < INSTANCE_COUNT; i++) {
        int row = i / GRID;
        int col = i % GRID;
        mat4Translate(data + i * 16,
                      OFFSET + col * SPACING,
                      OFFSET + row * SPACING,
                      0.0f);
    }
    vkUnmapMemory(ctx->device, stagingMem);

    ctx->createBuffer(ssboSize,
                      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      ssboBuffer, ssboMemory);

    VkCommandBufferAllocateInfo ai{};
    ai.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool        = ctx->commandPool;
    ai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(ctx->device, &ai, &cmd);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    VkBufferCopy region{ 0, 0, ssboSize };
    vkCmdCopyBuffer(cmd, stagingBuf, ssboBuffer, 1, &region);

    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers    = &cmd;
    vkQueueSubmit(ctx->graphicsQueue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(ctx->graphicsQueue);

    vkFreeCommandBuffers(ctx->device, ctx->commandPool, 1, &cmd);
    vkDestroyBuffer(ctx->device, stagingBuf, nullptr);
    vkFreeMemory(ctx->device, stagingMem, nullptr);

    LOGI("SSBO created: %zu bytes (%.1f KB)", (size_t)ssboSize, ssboSize / 1024.0f);
}

// ──────────────────────────────────────────────────────────
// Texture 模式：创建 RGBA32F 实例数据纹理
// 纹理尺寸：4 × INSTANCE_COUNT（宽=4列，高=实例数）
// 每行 = 一个实例的 mat4（列主序，每列一个 texel = vec4）
// ──────────────────────────────────────────────────────────
void InstanceRenderer::createInstanceTexture()
{
    constexpr uint32_t TEX_WIDTH  = 4;
    constexpr uint32_t TEX_HEIGHT = INSTANCE_COUNT;
    constexpr VkDeviceSize texSize = (VkDeviceSize)TEX_WIDTH * TEX_HEIGHT * 4 * sizeof(float);

    // ── 准备 CPU 数据（与 createSSBO 相同的网格布局）──
    VkBuffer       stagingBuf;
    VkDeviceMemory stagingMem;
    ctx->createBuffer(texSize,
                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      stagingBuf, stagingMem);

    float* data;
    vkMapMemory(ctx->device, stagingMem, 0, texSize, 0, (void**)&data);

    const int GRID      = 100;
    const float SPACING = 0.12f;
    const float OFFSET  = -(GRID * SPACING * 0.5f);

    for (int i = 0; i < (int)INSTANCE_COUNT; i++) {
        int row = i / GRID;
        int col = i % GRID;
        float mat[16];
        mat4Translate(mat, OFFSET + col * SPACING, OFFSET + row * SPACING, 0.0f);
        memcpy(data + i * 16, mat, 64);
    }
    vkUnmapMemory(ctx->device, stagingMem);

    // ── 创建 VkImage（RGBA32F，SAMPLED + TRANSFER_DST）──
    VkImageCreateInfo ici{};
    ici.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType     = VK_IMAGE_TYPE_2D;
    ici.format        = VK_FORMAT_R32G32B32A32_SFLOAT;
    ici.extent        = { TEX_WIDTH, TEX_HEIGHT, 1 };
    ici.mipLevels     = 1;
    ici.arrayLayers   = 1;
    ici.samples       = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling        = VK_IMAGE_TILING_OPTIMAL;
    ici.usage         = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VK_CHECK(vkCreateImage(ctx->device, &ici, nullptr, &instanceImage));

    VkMemoryRequirements memReq;
    vkGetImageMemoryRequirements(ctx->device, instanceImage, &memReq);
    VkMemoryAllocateInfo mai{};
    mai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize  = memReq.size;
    mai.memoryTypeIndex = ctx->findMemoryType(memReq.memoryTypeBits,
                                               VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkAllocateMemory(ctx->device, &mai, nullptr, &instanceImageMemory));
    VK_CHECK(vkBindImageMemory(ctx->device, instanceImage, instanceImageMemory, 0));

    // ── 一次性 CommandBuffer：layout 转换 + 拷贝 ──
    VkCommandBufferAllocateInfo ai{};
    ai.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool        = ctx->commandPool;
    ai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(ctx->device, &ai, &cmd);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    // UNDEFINED → TRANSFER_DST_OPTIMAL
    VkImageMemoryBarrier barrier{};
    barrier.sType               = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout           = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout           = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image               = instanceImage;
    barrier.subresourceRange    = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    barrier.srcAccessMask       = 0;
    barrier.dstAccessMask       = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);

    // Buffer → Image copy
    VkBufferImageCopy region{};
    region.bufferOffset      = 0;
    region.bufferRowLength   = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource  = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    region.imageOffset       = { 0, 0, 0 };
    region.imageExtent       = { TEX_WIDTH, TEX_HEIGHT, 1 };
    vkCmdCopyBufferToImage(cmd, stagingBuf, instanceImage,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    // TRANSFER_DST_OPTIMAL → SHADER_READ_ONLY_OPTIMAL
    barrier.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, 1, &barrier);

    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers    = &cmd;
    vkQueueSubmit(ctx->graphicsQueue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(ctx->graphicsQueue);
    vkFreeCommandBuffers(ctx->device, ctx->commandPool, 1, &cmd);

    vkDestroyBuffer(ctx->device, stagingBuf, nullptr);
    vkFreeMemory(ctx->device, stagingMem, nullptr);

    // ── ImageView ──
    VkImageViewCreateInfo ivci{};
    ivci.sType            = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ivci.image            = instanceImage;
    ivci.viewType         = VK_IMAGE_VIEW_TYPE_2D;
    ivci.format           = VK_FORMAT_R32G32B32A32_SFLOAT;
    ivci.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VK_CHECK(vkCreateImageView(ctx->device, &ivci, nullptr, &instanceImageView));

    // ── Sampler（NEAREST，数据纹理不需要插值）──
    VkSamplerCreateInfo sci{};
    sci.sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sci.magFilter    = VK_FILTER_NEAREST;
    sci.minFilter    = VK_FILTER_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VK_CHECK(vkCreateSampler(ctx->device, &sci, nullptr, &instanceSampler));

    LOGI("Instance texture created: %u x %u RGBA32F (%.1f KB)",
         TEX_WIDTH, TEX_HEIGHT, texSize / 1024.0f);
}

// ──────────────────────────────────────────────────────────
// 创建顶点 / 索引 buffer（Cube 或 Sphere，由 USE_SPHERE_MESH 决定）
// ──────────────────────────────────────────────────────────
void InstanceRenderer::createMesh()
{
#if USE_SPHERE_MESH
    generateSphere();
    const float*    rawVerts  = SPHERE_VERTICES;
    const uint16_t* rawIdx    = SPHERE_INDICES;
    VkDeviceSize    vSize     = sizeof(SPHERE_VERTICES);
    VkDeviceSize    iSize     = sizeof(SPHERE_INDICES);
    indexCount = sizeof(SPHERE_INDICES) / sizeof(uint16_t);
#else
    const float*    rawVerts  = CUBE_VERTICES;
    const uint16_t* rawIdx    = CUBE_INDICES;
    VkDeviceSize    vSize     = sizeof(CUBE_VERTICES);
    VkDeviceSize    iSize     = sizeof(CUBE_INDICES);
    indexCount = sizeof(CUBE_INDICES) / sizeof(uint16_t);
#endif

    // 顶点 buffer
    VkBuffer stagingV; VkDeviceMemory stagingVM;
    ctx->createBuffer(vSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      stagingV, stagingVM);
    void* vData;
    vkMapMemory(ctx->device, stagingVM, 0, vSize, 0, &vData);
    memcpy(vData, rawVerts, vSize);
    vkUnmapMemory(ctx->device, stagingVM);

    ctx->createBuffer(vSize,
                      VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      vertexBuffer, vertexMemory);

    // 索引 buffer
    VkBuffer stagingI; VkDeviceMemory stagingIM;
    ctx->createBuffer(iSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      stagingI, stagingIM);
    void* iData;
    vkMapMemory(ctx->device, stagingIM, 0, iSize, 0, &iData);
    memcpy(iData, rawIdx, iSize);
    vkUnmapMemory(ctx->device, stagingIM);

    ctx->createBuffer(iSize,
                      VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                      indexBuffer, indexMemory);

    // 一次性 copy V+I
    VkCommandBufferAllocateInfo ai{};
    ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool = ctx->commandPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd;
    vkAllocateCommandBuffers(ctx->device, &ai, &cmd);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    VkBufferCopy vCopy{ 0,0,vSize };
    VkBufferCopy iCopy{ 0,0,iSize };
    vkCmdCopyBuffer(cmd, stagingV, vertexBuffer, 1, &vCopy);
    vkCmdCopyBuffer(cmd, stagingI, indexBuffer,  1, &iCopy);

    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkQueueSubmit(ctx->graphicsQueue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(ctx->graphicsQueue);

    vkFreeCommandBuffers(ctx->device, ctx->commandPool, 1, &cmd);
    vkDestroyBuffer(ctx->device, stagingV, nullptr); vkFreeMemory(ctx->device, stagingVM, nullptr);
    vkDestroyBuffer(ctx->device, stagingI, nullptr); vkFreeMemory(ctx->device, stagingIM, nullptr);
}

// ──────────────────────────────────────────────────────────
// Descriptor：binding=0 绑定实例数据（SSBO 或 Texture，按开关切换）
// ──────────────────────────────────────────────────────────
void InstanceRenderer::createDescriptors()
{
    VkDescriptorSetLayoutBinding binding{};
    binding.binding         = 0;
#if USE_TEXTURE_MODE
    binding.descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
#else
    binding.descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
#endif
    binding.descriptorCount = 1;
    binding.stageFlags      = VK_SHADER_STAGE_VERTEX_BIT;

    VkDescriptorSetLayoutCreateInfo lci{};
    lci.sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    lci.bindingCount = 1;
    lci.pBindings    = &binding;
    VK_CHECK(vkCreateDescriptorSetLayout(ctx->device, &lci, nullptr, &descriptorSetLayout));

    VkDescriptorPoolSize poolSize{};
#if USE_TEXTURE_MODE
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
#else
    poolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
#endif
    poolSize.descriptorCount = 1;

    VkDescriptorPoolCreateInfo pci{};
    pci.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pci.maxSets       = 1;
    pci.poolSizeCount = 1;
    pci.pPoolSizes    = &poolSize;
    VK_CHECK(vkCreateDescriptorPool(ctx->device, &pci, nullptr, &descriptorPool));

    VkDescriptorSetAllocateInfo dsai{};
    dsai.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool     = descriptorPool;
    dsai.descriptorSetCount = 1;
    dsai.pSetLayouts        = &descriptorSetLayout;
    VK_CHECK(vkAllocateDescriptorSets(ctx->device, &dsai, &descriptorSet));

    VkWriteDescriptorSet write{};
    write.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet          = descriptorSet;
    write.dstBinding      = 0;
    write.descriptorCount = 1;

#if USE_TEXTURE_MODE
    VkDescriptorImageInfo imgInfo{};
    imgInfo.sampler     = instanceSampler;
    imgInfo.imageView   = instanceImageView;
    imgInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo      = &imgInfo;
#else
    VkDescriptorBufferInfo bufInfo{};
    bufInfo.buffer = ssboBuffer;
    bufInfo.offset = 0;
    bufInfo.range  = VK_WHOLE_SIZE;
    write.descriptorType  = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo     = &bufInfo;
#endif
    vkUpdateDescriptorSets(ctx->device, 1, &write, 0, nullptr);
}

// ──────────────────────────────────────────────────────────
// 加载 SPIR-V
// ──────────────────────────────────────────────────────────
std::vector<uint8_t> InstanceRenderer::loadSPIRV(const char* path)
{
    AAsset* asset = AAssetManager_open(assetMgr, path, AASSET_MODE_BUFFER);
    assert(asset && "Shader spv not found in assets!");
    size_t size = AAsset_getLength(asset);
    std::vector<uint8_t> buf(size);
    AAsset_read(asset, buf.data(), size);
    AAsset_close(asset);
    return buf;
}

VkShaderModule InstanceRenderer::createShaderModule(const std::vector<uint8_t>& code)
{
    VkShaderModuleCreateInfo ci{};
    ci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = code.size();
    ci.pCode    = reinterpret_cast<const uint32_t*>(code.data());
    VkShaderModule mod;
    VK_CHECK(vkCreateShaderModule(ctx->device, &ci, nullptr, &mod));
    return mod;
}

// ──────────────────────────────────────────────────────────
// Graphics Pipeline
// ──────────────────────────────────────────────────────────
void InstanceRenderer::createPipeline()
{
#if USE_TEXTURE_MODE
    auto vertCode = loadSPIRV("shaders/instance_tex.vert.spv");
#else
    auto vertCode = loadSPIRV("shaders/instance_ssbo.vert.spv");
#endif
    auto fragCode = loadSPIRV("shaders/instance.frag.spv");
    VkShaderModule vertMod = createShaderModule(vertCode);
    VkShaderModule fragMod = createShaderModule(fragCode);

    VkPipelineShaderStageCreateInfo stages[2] = {};
    stages[0].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertMod;
    stages[0].pName  = "main";
    stages[1].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragMod;
    stages[1].pName  = "main";

    // 顶点输入：只有 position（vec3，location=0）
    VkVertexInputBindingDescription vbd{};
    vbd.binding   = 0;
    vbd.stride    = sizeof(float) * 3;
    vbd.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription vad{};
    vad.location = 0;
    vad.binding  = 0;
    vad.format   = VK_FORMAT_R32G32B32_SFLOAT;
    vad.offset   = 0;

    VkPipelineVertexInputStateCreateInfo viState{};
    viState.sType                           = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    viState.vertexBindingDescriptionCount   = 1;
    viState.pVertexBindingDescriptions      = &vbd;
    viState.vertexAttributeDescriptionCount = 1;
    viState.pVertexAttributeDescriptions    = &vad;

    VkPipelineInputAssemblyStateCreateInfo iaState{};
    iaState.sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    iaState.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    // 动态 Viewport/Scissor：旋转或 Swapchain 重建后无需重建 Pipeline
    VkPipelineViewportStateCreateInfo vpState{};
    vpState.sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vpState.viewportCount = 1;
    vpState.scissorCount  = 1;
    // pViewports/pScissors 留 null，运行时由 vkCmdSetViewport/vkCmdSetScissor 设置

    VkDynamicState dynStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynState{};
    dynState.sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynState.dynamicStateCount = 2;
    dynState.pDynamicStates    = dynStates;

    VkPipelineRasterizationStateCreateInfo rsState{};
    rsState.sType       = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rsState.polygonMode = VK_POLYGON_MODE_FILL;
    rsState.cullMode    = VK_CULL_MODE_BACK_BIT;
    rsState.frontFace   = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rsState.lineWidth   = 1.0f;

    VkPipelineMultisampleStateCreateInfo msState{};
    msState.sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    msState.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blendAttach{};
    blendAttach.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                 VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    blendAttach.blendEnable    = VK_FALSE;

    VkPipelineColorBlendStateCreateInfo blendState{};
    blendState.sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blendState.attachmentCount = 1;
    blendState.pAttachments    = &blendAttach;

    // PipelineLayout：DescriptorSet + PushConstant（ViewProj）
    VkPushConstantRange pcRange{};
    pcRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pcRange.offset     = 0;
    pcRange.size       = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo plci{};
    plci.sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.setLayoutCount         = 1;
    plci.pSetLayouts            = &descriptorSetLayout;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges    = &pcRange;
    VK_CHECK(vkCreatePipelineLayout(ctx->device, &plci, nullptr, &pipelineLayout));

    VkGraphicsPipelineCreateInfo gpci{};
    gpci.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.stageCount          = 2;
    gpci.pStages             = stages;
    gpci.pVertexInputState   = &viState;
    gpci.pInputAssemblyState = &iaState;
    gpci.pViewportState      = &vpState;
    gpci.pRasterizationState = &rsState;
    gpci.pMultisampleState   = &msState;
    gpci.pColorBlendState    = &blendState;
    gpci.pDynamicState       = &dynState;
    gpci.layout              = pipelineLayout;
    gpci.renderPass          = ctx->renderPass;
    gpci.subpass             = 0;

    VK_CHECK(vkCreateGraphicsPipelines(ctx->device, VK_NULL_HANDLE, 1, &gpci, nullptr, &pipeline));

    vkDestroyShaderModule(ctx->device, vertMod, nullptr);
    vkDestroyShaderModule(ctx->device, fragMod, nullptr);
    LOGI("Graphics pipeline created.");
}

// ──────────────────────────────────────────────────────────
// 分配 CommandBuffer
// ──────────────────────────────────────────────────────────
void InstanceRenderer::createCommandBuffer()
{
    VkCommandBufferAllocateInfo ai{};
    ai.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    ai.commandPool        = ctx->commandPool;
    ai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(ctx->device, &ai, &commandBuffer));
}

// ──────────────────────────────────────────────────────────
// ViewProj 矩阵（随时间旋转，方便观察 10000 个 cube）
// ──────────────────────────────────────────────────────────
void InstanceRenderer::buildViewProjMatrix(float* out16, float /*time*/)
{
    float aspect = (float)ctx->swapchainExtent.width / (float)ctx->swapchainExtent.height;

    // 列主序：vp = proj * view
    float proj[16], view[16], vp[16];
    mat4Perspective(proj, 0.785f /*45 deg*/, aspect, 0.1f, 100.0f);
    mat4LookAt(view, 8.0f);   // 相机在 Z=8 看向原点
    mat4Mul(vp, proj, view);  // proj * view

    memcpy(out16, vp, 64);
}

// ──────────────────────────────────────────────────────────
// drawFrame：每帧调用
// ──────────────────────────────────────────────────────────
void InstanceRenderer::drawFrame()
{
    static float time = 0.0f;
    time += 0.016f;

    // 等待上一帧完成（fence signal 后 GPU 已完成，此时读取上一帧 Timestamp 安全）
    vkWaitForFences(ctx->device, 1, &ctx->inFlightFence, VK_TRUE, UINT64_MAX);

    // ── GPU Timestamp 读取（上一帧，方案A）──
    if (totalFrames > 0 && ctx->timestampValidBits > 0) {
        uint64_t timestamps[2] = {0, 0};
        VkResult queryResult = vkGetQueryPoolResults(
            ctx->device, ctx->timestampQueryPool, 0, 2,
            sizeof(timestamps), timestamps, sizeof(uint64_t),
            VK_QUERY_RESULT_64_BIT
        );
        if (queryResult == VK_SUCCESS && timestamps[1] > timestamps[0]) {
            double gpuMs = (timestamps[1] - timestamps[0])
                           * ctx->deviceProps.limits.timestampPeriod * 1e-6;
            gpuTimeAccumMs += gpuMs;
            gpuTimeSamples++;
        }
    }

    // 先 acquire，再 reset fence
    // 避免 acquire 返回 OUT_OF_DATE 后 return，fence 已 reset 但未被 signal 导致下帧永久阻塞
    uint32_t imageIndex;
    VkResult result = vkAcquireNextImageKHR(ctx->device, ctx->swapchain, UINT64_MAX,
                                             ctx->imageAvailableSemaphore,
                                             VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        vkResetFences(ctx->device, 1, &ctx->inFlightFence);
        return;
    }
    vkResetFences(ctx->device, 1, &ctx->inFlightFence);

    // 录制 CommandBuffer
    vkResetCommandBuffer(commandBuffer, 0);

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    vkBeginCommandBuffer(commandBuffer, &bi);

    // ★ GPU Timestamp slot 0：帧渲染开始（仅 timestampValidBits > 0 时有效）
    if (ctx->timestampValidBits > 0) {
        vkCmdResetQueryPool(commandBuffer, ctx->timestampQueryPool, 0, VulkanContext::TIMESTAMP_COUNT);
        vkCmdWriteTimestamp(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                            ctx->timestampQueryPool, 0);
    }

    VkClearValue clearColor = { {{0.1f, 0.1f, 0.15f, 1.0f}} };
    VkRenderPassBeginInfo rpbi{};
    rpbi.sType             = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rpbi.renderPass        = ctx->renderPass;
    rpbi.framebuffer       = ctx->framebuffers[imageIndex];
    rpbi.renderArea.extent = ctx->swapchainExtent;
    rpbi.clearValueCount   = 1;
    rpbi.pClearValues      = &clearColor;

    vkCmdBeginRenderPass(commandBuffer, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);

    // 动态设置 Viewport / Scissor（与 PC 端对齐，支持旋转/resize 自适应）
    VkViewport viewport{ 0.0f, 0.0f,
        (float)ctx->swapchainExtent.width, (float)ctx->swapchainExtent.height,
        0.0f, 1.0f };
    VkRect2D scissor{ {0, 0}, ctx->swapchainExtent };
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    // 绑定 SSBO descriptor set（binding=0）
    vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
                            pipelineLayout, 0, 1, &descriptorSet, 0, nullptr);

    // 推送 ViewProj 矩阵
    PushConstants pc{};
    buildViewProjMatrix(pc.viewProj, time);
    vkCmdPushConstants(commandBuffer, pipelineLayout,
                       VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstants), &pc);

    // 绑定顶点 / 索引 buffer
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commandBuffer, 0, 1, &vertexBuffer, &offset);
    vkCmdBindIndexBuffer(commandBuffer, indexBuffer, 0, VK_INDEX_TYPE_UINT16);

    // ★ 核心调用：一次 draw call 渲染 10000 个实例
    //   VS 里通过 gl_InstanceIndex 从 SSBO 取每个实例的 transform
    vkCmdDrawIndexed(commandBuffer, indexCount, INSTANCE_COUNT, 0, 0, 0);

    vkCmdEndRenderPass(commandBuffer);

    // ★ GPU Timestamp slot 1：帧渲染结束（所有 fragment 写完）
    if (ctx->timestampValidBits > 0) {
        vkCmdWriteTimestamp(commandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                            ctx->timestampQueryPool, 1);
    }

    VK_CHECK(vkEndCommandBuffer(commandBuffer));

    // 提交
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.waitSemaphoreCount   = 1;
    si.pWaitSemaphores      = &ctx->imageAvailableSemaphore;
    si.pWaitDstStageMask    = &waitStage;
    si.commandBufferCount   = 1;
    si.pCommandBuffers      = &commandBuffer;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores    = &ctx->renderFinishedSemaphore;
    VK_CHECK(vkQueueSubmit(ctx->graphicsQueue, 1, &si, ctx->inFlightFence));

    // Present（忽略 OUT_OF_DATE/SUBOPTIMAL，手机端由 Android 生命周期重建）
    VkPresentInfoKHR pi{ VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores    = &ctx->renderFinishedSemaphore;
    pi.swapchainCount     = 1;
    pi.pSwapchains        = &ctx->swapchain;
    pi.pImageIndices      = &imageIndex;
    vkQueuePresentKHR(ctx->graphicsQueue, &pi);  // 非致命错误忽略

    // ── 方案B：vkQueueWaitIdle CPU 采样（仅 timestampValidBits==0 时启用）──
    // 原理：Submit 不带 semaphore 的裸命令 → WaitIdle → 两侧 CPU 时间差
    //       = GPU 实际执行时间（含驱动调度开销，误差约 0.1~0.5ms）
    // 策略：每 WAITIDLE_SAMPLE_INTERVAL 帧采样一次，避免每帧串行化拖慢帧率
    //       采样帧本身会有额外延迟，不计入 FPS 统计
    if (ctx->timestampValidBits == 0) {
        waitIdleSampleCounter++;
        if (waitIdleSampleCounter >= WAITIDLE_SAMPLE_INTERVAL) {
            waitIdleSampleCounter = 0;

            // 等当前帧 fence 确保上一帧完成后，提交一个独立的计时 submit
            // 重用已录制好的 commandBuffer（内容与本帧相同）
            VkCommandBuffer timerCmd;
            VkCommandBufferAllocateInfo ai{};
            ai.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            ai.commandPool        = ctx->commandPool;
            ai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            ai.commandBufferCount = 1;
            vkAllocateCommandBuffers(ctx->device, &ai, &timerCmd);

            // 录制与正常帧完全相同的内容（不带 semaphore，不带 Present）
            VkCommandBufferBeginInfo tbi{};
            tbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            tbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vkBeginCommandBuffer(timerCmd, &tbi);

            VkClearValue clr = { {{0.1f, 0.1f, 0.15f, 1.0f}} };
            VkRenderPassBeginInfo trpbi{};
            trpbi.sType             = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            trpbi.renderPass        = ctx->renderPass;
            trpbi.framebuffer       = ctx->framebuffers[imageIndex];
            trpbi.renderArea.extent = ctx->swapchainExtent;
            trpbi.clearValueCount   = 1;
            trpbi.pClearValues      = &clr;

            vkCmdBeginRenderPass(timerCmd, &trpbi, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdBindPipeline(timerCmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);

            VkViewport tvp{ 0.0f, 0.0f,
                (float)ctx->swapchainExtent.width, (float)ctx->swapchainExtent.height,
                0.0f, 1.0f };
            VkRect2D tsc{ {0, 0}, ctx->swapchainExtent };
            vkCmdSetViewport(timerCmd, 0, 1, &tvp);
            vkCmdSetScissor(timerCmd, 0, 1, &tsc);

            vkCmdBindDescriptorSets(timerCmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipelineLayout, 0, 1, &descriptorSet, 0, nullptr);

            PushConstants tpc{};
            buildViewProjMatrix(tpc.viewProj, 0.0f);
            vkCmdPushConstants(timerCmd, pipelineLayout,
                               VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstants), &tpc);

            VkDeviceSize toff = 0;
            vkCmdBindVertexBuffers(timerCmd, 0, 1, &vertexBuffer, &toff);
            vkCmdBindIndexBuffer(timerCmd, indexBuffer, 0, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(timerCmd, indexCount, INSTANCE_COUNT, 0, 0, 0);
            vkCmdEndRenderPass(timerCmd);
            vkEndCommandBuffer(timerCmd);

            // ★ 关键：先等队列完全空闲（VSync Present 完成），再开始计时
            // 不加这步，WaitIdle 会把 Present 的 VSync 等待也计进去，导致虚高
            vkQueueWaitIdle(ctx->graphicsQueue);

            // Submit 不带任何 semaphore，提交后立即 WaitIdle，CPU 两侧计时
            VkSubmitInfo tsi{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
            tsi.commandBufferCount = 1;
            tsi.pCommandBuffers    = &timerCmd;

            double t0 = nowSec();
            vkQueueSubmit(ctx->graphicsQueue, 1, &tsi, VK_NULL_HANDLE);
            vkQueueWaitIdle(ctx->graphicsQueue);  // 等 GPU 真正完成
            double t1 = nowSec();

            waitIdleLastMs = (t1 - t0) * 1000.0;

            vkFreeCommandBuffers(ctx->device, ctx->commandPool, 1, &timerCmd);
        }
    }

    // ── 每秒输出一次 FPS + 真实 GPU 渲染耗时 ──
    totalFrames++;
    fpsFrameCount++;
    double fpsNow = nowSec();
    double elapsed = fpsNow - fpsLastTimeSec;
    if (elapsed >= 1.0) {
        float fps      = (float)(fpsFrameCount / elapsed);
        float cpuMs    = (float)(elapsed * 1000.0 / fpsFrameCount);
        float gpuAvgMs;
        if (ctx->timestampValidBits > 0) {
            // 方案A：GPU Timestamp（准确）
            gpuAvgMs = (gpuTimeSamples > 0)
                       ? (float)(gpuTimeAccumMs / gpuTimeSamples) : 0.0f;
        } else {
            // 方案B：WaitIdle 采样（每100帧一次，含驱动调度开销）
            gpuAvgMs = (float)waitIdleLastMs;
        }
        LOGI("[Frame] FPS: %.1f  CPU-FrameTime: %.2f ms  GPU-RenderTime: %.3f ms%s  TotalFrames: %llu",
             fps, cpuMs, gpuAvgMs,
             ctx->timestampValidBits == 0 ? " (WaitIdle~)" : "",
             (unsigned long long)totalFrames);
        fpsFrameCount  = 0;
        fpsLastTimeSec = fpsNow;
        gpuTimeAccumMs = 0.0;
        gpuTimeSamples = 0;
    }
}
// ──────────────────────────────────────────────────────────
// destroy
// ──────────────────────────────────────────────────────────
void InstanceRenderer::destroy()
{
    vkDeviceWaitIdle(ctx->device);

    vkDestroyPipeline(ctx->device, pipeline, nullptr);
    vkDestroyPipelineLayout(ctx->device, pipelineLayout, nullptr);
    vkDestroyDescriptorPool(ctx->device, descriptorPool, nullptr);
    vkDestroyDescriptorSetLayout(ctx->device, descriptorSetLayout, nullptr);

#if USE_TEXTURE_MODE
    vkDestroySampler(ctx->device, instanceSampler, nullptr);
    vkDestroyImageView(ctx->device, instanceImageView, nullptr);
    vkDestroyImage(ctx->device, instanceImage, nullptr);
    vkFreeMemory(ctx->device, instanceImageMemory, nullptr);
#else
    vkDestroyBuffer(ctx->device, ssboBuffer, nullptr);
    vkFreeMemory(ctx->device, ssboMemory, nullptr);
#endif

    vkDestroyBuffer(ctx->device, vertexBuffer, nullptr);
    vkFreeMemory(ctx->device, vertexMemory, nullptr);
    vkDestroyBuffer(ctx->device, indexBuffer, nullptr);
    vkFreeMemory(ctx->device, indexMemory, nullptr);
}
