#version 450

// ────────────────────────────────────────────────────────
// SSBO：存放所有实例的 transform 矩阵
// 这是测试的核心：VS 阶段直接从 SSBO 按 gl_InstanceIndex 读取
// 对应 UE HISM 改造后的数据读取方式
// ────────────────────────────────────────────────────────
layout(set = 0, binding = 0) readonly buffer InstanceBuffer {
    mat4 transforms[];   // 每个实例一个 4x4 矩阵，64字节
} instanceData;

// 顶点输入：单个 cube 的局部空间顶点
layout(location = 0) in vec3 inPosition;

// 输出到 FS
layout(location = 0) out vec3 outColor;

// 简单的透视投影矩阵（通过 push constant 传入）
layout(push_constant) uniform PushConstants {
    mat4 viewProj;
} pc;

void main()
{
    // 从 SSBO 取当前实例的 transform
    mat4 model = instanceData.transforms[gl_InstanceIndex];

    // MVP 变换
    gl_Position = pc.viewProj * model * vec4(inPosition, 1.0);

    // 用 instanceIndex 生成不同颜色，方便肉眼验证每个实例都被正确渲染
    float t = float(gl_InstanceIndex) / 10000.0;
    outColor = vec3(t, 1.0 - t, 0.5);
}
