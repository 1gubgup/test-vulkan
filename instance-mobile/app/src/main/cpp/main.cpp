#include <android/native_activity.h>
#include <android_native_app_glue.h>
#include <android/asset_manager.h>
#include <cstring>

#include "VulkanContext.h"
#include "InstanceRenderer.h"

// ──────────────────────────────────────────────────────────
// 全局状态
// ──────────────────────────────────────────────────────────
struct AppState {
    VulkanContext    vulkan;
    InstanceRenderer renderer;
    bool             initialized = false;
    bool             running     = false;
};

static AppState g_app;

// ──────────────────────────────────────────────────────────
// 初始化 Vulkan（窗口 ready 后调用）
// ──────────────────────────────────────────────────────────
static void onWindowInit(android_app* app)
{
    if (g_app.initialized) return;

    LOGI("Window ready, initializing Vulkan...");
    g_app.vulkan.init(app->window);
    g_app.renderer.init(&g_app.vulkan, app->activity->assetManager);
    g_app.initialized = true;
    g_app.running     = true;
    LOGI("Initialization complete. Starting render loop.");
}

// ──────────────────────────────────────────────────────────
// 销毁
// ──────────────────────────────────────────────────────────
static void onWindowDestroy()
{
    if (!g_app.initialized) return;
    g_app.running = false;
    g_app.renderer.destroy();
    g_app.vulkan.destroy();
    g_app.initialized = false;
    LOGI("Vulkan destroyed.");
}

// ──────────────────────────────────────────────────────────
// Android 系统事件回调
// ──────────────────────────────────────────────────────────
static void handleAppCmd(android_app* app, int32_t cmd)
{
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app->window) onWindowInit(app);
            break;
        case APP_CMD_TERM_WINDOW:
            onWindowDestroy();
            break;
        case APP_CMD_GAINED_FOCUS:
            g_app.running = true;
            break;
        case APP_CMD_LOST_FOCUS:
            g_app.running = false;
            break;
        default:
            break;
    }
}

// ──────────────────────────────────────────────────────────
// 主入口（NativeActivity 模式）
// ──────────────────────────────────────────────────────────
void android_main(android_app* app)
{
    app->onAppCmd = handleAppCmd;

    LOGI("InstanceTest started.");

    while (true) {
        // 处理系统事件
        int events;
        android_poll_source* source;
        int result = ALooper_pollOnce(g_app.running ? 0 : -1,
                                      nullptr, &events, (void**)&source);
        if (result >= 0 && source) {
            source->process(app, source);
        }

        // App 要求退出
        if (app->destroyRequested) {
            onWindowDestroy();
            LOGI("App destroy requested, exiting.");
            return;
        }

        // 渲染帧
        if (g_app.initialized && g_app.running) {
            g_app.renderer.drawFrame();
        }
    }
}
