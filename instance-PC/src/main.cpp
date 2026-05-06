#include "VulkanContext.h"
#include "InstanceRenderer.h"

// ──────────────────────────────────────────────────────────
// 全局状态（对应 mobile 的 AppState）
// ──────────────────────────────────────────────────────────
struct AppState {
    VulkanContext    vulkan;
    InstanceRenderer renderer;
    bool             initialized = false;
    bool             running     = false;
    HINSTANCE        hInstance   = nullptr;
    HWND             hwnd        = nullptr;
};

static AppState g_app;

// ──────────────────────────────────────────────────────────
// 初始化 Vulkan（窗口创建完成后调用，对应 mobile onWindowInit）
// ──────────────────────────────────────────────────────────
static void onWindowInit()
{
    if (g_app.initialized) return;

    LOGI("Window ready, initializing Vulkan...");
    g_app.vulkan.init(g_app.hInstance, g_app.hwnd);

    // PC 版：shader 路径 = exe 目录下的 shaders 子目录
    char exePath[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    std::string exeDir(exePath);
    auto pos = exeDir.find_last_of("\\/");
    if (pos != std::string::npos) exeDir = exeDir.substr(0, pos);
    std::string shaderDir = exeDir + "/shaders";

    g_app.renderer.init(&g_app.vulkan, shaderDir.c_str());
    g_app.initialized = true;
    g_app.running     = true;
    LOGI("Initialization complete. Starting render loop.");
}

// ──────────────────────────────────────────────────────────
// 销毁（对应 mobile onWindowDestroy）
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
// Win32 窗口消息回调（对应 mobile handleAppCmd）
// ──────────────────────────────────────────────────────────
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_DESTROY:
            onWindowDestroy();
            PostQuitMessage(0);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                // 通过 DestroyWindow 触发 WM_DESTROY，走统一销毁流程
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_ACTIVATE:
            // 对应 APP_CMD_GAINED_FOCUS / APP_CMD_LOST_FOCUS
            g_app.running = (LOWORD(wParam) != WA_INACTIVE);
            return 0;
        case WM_SIZE:
            // 窗口最小化时暂停渲染
            if (wParam == SIZE_MINIMIZED)
                g_app.running = false;
            else if (g_app.initialized)
                g_app.running = true;
            return 0;
        default:
            return DefWindowProcA(hwnd, msg, wParam, lParam);
    }
}

// ──────────────────────────────────────────────────────────
// Win32 入口（对应 android_main）
// ──────────────────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/,
                   LPSTR /*lpCmdLine*/, int /*nCmdShow*/)
{
    // 同时打开一个控制台窗口，方便查看日志（对应 logcat）
    AllocConsole();
    FILE* dummy;
    freopen_s(&dummy, "CONOUT$", "w", stdout);
    freopen_s(&dummy, "CONOUT$", "w", stderr);

    LOGI("InstanceTest PC started.");

    // ── 注册窗口类 ──
    WNDCLASSEXA wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = "InstanceTestWnd";
    RegisterClassExA(&wc);

    // ── 创建窗口（1280×720）──
    const int W = 1280, H = 720;
    RECT rect = { 0, 0, W, H };
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    HWND hwnd = CreateWindowExA(
        0, "InstanceTestWnd", "Vulkan Instance Test - PC",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, hInstance, nullptr
    );

    g_app.hInstance = hInstance;
    g_app.hwnd      = hwnd;

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    // ── 初始化 Vulkan（窗口已就绪）──
    onWindowInit();

    // ── 主循环（对应 mobile while(true)）──
    MSG msg{};
    while (true) {
        // 处理 Windows 消息
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
            if (msg.message == WM_QUIT) {
                LOGI("WM_QUIT received, exiting.");
                return 0;
            }
        }

        // 渲染帧
        if (g_app.initialized && g_app.running) {
            g_app.renderer.drawFrame();
        }
    }

    return 0;
}
