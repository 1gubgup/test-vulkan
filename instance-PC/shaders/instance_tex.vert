#version 450

// ────────────────────────────────────────────────────────
// Texture 模式：把实例 transform 矩阵打包进一张 RGBA32F 纹理
// 每个 mat4 占 4 个 texel（每 texel = vec4 = 一列）
// 纹理布局：宽 = 4（列），高 = INSTANCE_COUNT（行）
//   texel(0, i) = col0 of transforms[i]
//   texel(1, i) = col1 of transforms[i]
//   texel(2, i) = col2 of transforms[i]
//   texel(3, i) = col3 of transforms[i]
//
// 对比 SSBO 模式，此方式模拟 UE 中 InstanceDataTexture 的做法
// ────────────────────────────────────────────────────────
layout(set = 0, binding = 0) uniform sampler2D instanceTex;

// 顶点输入：单个 cube 的局部空间顶点
layout(location = 0) in vec3 inPosition;

// 输出到 FS
layout(location = 0) out vec3 outColor;

// 透视投影矩阵（通过 push constant 传入）
layout(push_constant) uniform PushConstants {
    mat4 viewProj;
} pc;

void main()
{
    // 从纹理重建当前实例的 mat4（列主序）
    // gl_InstanceIndex 对应纹理的行，0~3 对应四列
    int row = gl_InstanceIndex;
    vec4 col0 = texelFetch(instanceTex, ivec2(0, row), 0);
    vec4 col1 = texelFetch(instanceTex, ivec2(1, row), 0);
    vec4 col2 = texelFetch(instanceTex, ivec2(2, row), 0);
    vec4 col3 = texelFetch(instanceTex, ivec2(3, row), 0);

    // GLSL mat4(col0, col1, col2, col3) 构造列主序矩阵
    mat4 model = mat4(col0, col1, col2, col3);

    // MVP 变换
    gl_Position = pc.viewProj * model * vec4(inPosition, 1.0);

    // 用 instanceIndex 生成不同颜色（与 SSBO 模式相同，方便视觉对比）
    float t = float(gl_InstanceIndex) / 10000.0;
    outColor = vec3(t, 1.0 - t, 0.5);
}
