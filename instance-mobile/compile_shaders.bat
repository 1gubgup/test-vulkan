@echo off
setlocal

REM ───────────────────────────────────────────────────────────
REM 编译 GLSL -> SPIR-V
REM 需要安装 Vulkan SDK：https://vulkan.lunarg.com/sdk/home
REM ───────────────────────────────────────────────────────────

set SHADER_DIR=%~dp0app\src\main\assets\shaders

REM 1. 优先用 PATH 里的 glslc
where glslc >nul 2>nul
if %ERRORLEVEL%==0 (
    set GLSLC=glslc
    goto :compile
)

REM 2. 找 VULKAN_SDK 环境变量
if defined VULKAN_SDK (
    if exist "%VULKAN_SDK%\Bin\glslc.exe" (
        set GLSLC="%VULKAN_SDK%\Bin\glslc.exe"
        goto :compile
    )
)

REM 3. 在常见安装位置搜索
for /d %%i in ("C:\VulkanSDK\*") do (
    if exist "%%i\Bin\glslc.exe" (
        set GLSLC="%%i\Bin\glslc.exe"
        goto :compile
    )
)

echo [ERROR] glslc not found.
echo Please install Vulkan SDK from https://vulkan.lunarg.com/sdk/home
echo Or add glslc to your PATH manually.
pause
exit /b 1

:compile
echo Using: %GLSLC%
echo.
echo Compiling instance_ssbo.vert ...
%GLSLC% "%SHADER_DIR%\instance_ssbo.vert" -o "%SHADER_DIR%\instance_ssbo.vert.spv"
if %ERRORLEVEL% neq 0 (
    echo [ERROR] instance_ssbo.vert compilation failed.
    pause
    exit /b 1
)

echo Compiling instance_tex.vert ...
%GLSLC% "%SHADER_DIR%\instance_tex.vert" -o "%SHADER_DIR%\instance_tex.vert.spv"
if %ERRORLEVEL% neq 0 (
    echo [ERROR] instance_tex.vert compilation failed.
    pause
    exit /b 1
)

echo Compiling instance.frag ...
%GLSLC% "%SHADER_DIR%\instance.frag" -o "%SHADER_DIR%\instance.frag.spv"
if %ERRORLEVEL% neq 0 (
    echo [ERROR] frag compilation failed.
    pause
    exit /b 1
)

echo.
echo [OK] Shader compilation done.
echo Output: %SHADER_DIR%\instance_ssbo.vert.spv
echo Output: %SHADER_DIR%\instance_tex.vert.spv
echo Output: %SHADER_DIR%\instance.frag.spv
pause
