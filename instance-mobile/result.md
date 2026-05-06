# 手机端实例化渲染方案对比 — Vulkan 实机测试报告

## 测试背景

UE HISM 手机端使用 UBO 存储实例 transform，UE 内 UBO 上限约 16KB（~64 实例），大量实例被迫拆分成多个 batch，draw call 数量爆炸。本次对比验证两种替代方案：

- **SSBO**：`readonly buffer`，Vulkan 1.0 核心能力
- **Texture**：`sampler2D RGBA32F`，与 UE InstanceDataTexture 原理相同

---

## 测试环境

| 项目 | 华为 MGA-LX9 | 红米 RMX2001 |
|--|--|--|
| GPU | Mali-G51 | Mali-G76 MC4 |
| 架构 | TBR（瓦片延迟渲染） | TBR（瓦片延迟渲染） |
| Vulkan API | 1.1.97 | 1.1.108 |
| Driver Version | 38.0.0 | 20.0.0 |
| `timestampValidBits` | 0（不支持 GPU Timestamp） | 0（不支持 GPU Timestamp） |
| 精确计时方案 | Android Profiler → System Trace → GPU completion 泳道 | Android Profiler → System Trace → GPU completion 泳道 |

---

## 一、SSBO 能力查询

| 指标 | 华为 MGA-LX9 | 红米 RMX2001 | 判断 |
|--|--|--|--|
| `maxStorageBufferRange` | 268,435,456 bytes（256 MB） | 268,435,456 bytes（256 MB） | **PASS** |
| `maxUniformBufferRange` | 65,536 bytes（64 KB） | 65,536 bytes（64 KB） | 体现当前 UBO 瓶颈 |
| `shaderStorageBufferArrayDynamicIndexing` | YES | YES | **PASS** |
| `vertexPipelineStoresAndAtomics` | NO | NO | N/A（只读不需要） |
| Memory Heap[0] | 7,460 MB [DEVICE_LOCAL] | 3,685 MB [DEVICE_LOCAL] | UMA 架构 |
| **Overall SSBO (read-only)** | **PASS** | **PASS** | 硬件能力满足 |

两台设备 SSBO 只读能力均全 PASS，VS 阶段通过 `gl_InstanceIndex` 动态索引无障碍。

---

## 二、功能验证

两种方案均通过功能验证：10,000 实例、1 次 instanced draw call，屏幕正确渲染红→绿渐变色块，每实例索引正确。

---

## 三、性能对比测试

> 数据来源：Android Profiler System Trace → GPU completion 泳道

### 场景 A：Cube 网格（12 三角/实例，10,000 实例，总 120K 三角）

#### 华为 MGA-LX9（Mali-G51）

| 模式 | 采样次数 | Avg | Max | Min | Std Dev |
|--|--|--|--|--|--|
| **SSBO** | 187 | **11.12 ms** | 15.19 ms | 4.26 ms | **1.82 ms** |
| **Texture** | 174 | **6.13 ms** | 8.36 ms | 2.98 ms | **1.35 ms** |

**结论：Texture 均值快约 5ms，稳定性也更好（Std Dev 1.35ms vs 1.82ms）。**

为排查原因，追加测试将实例数缩减至 256（三角面数维持约 131K 不变），SSBO 耗时仍约 10.5ms，与 10,000 实例时几乎无差异。这说明 SSBO 的开销**与实例数量无关**，推测是 Mali-G51 在 TBR Geometry Pass 阶段处理 SSBO 随机内存访问时产生的固定 stall。该行为在 Mali-G51 上稳定复现，具体底层机制需要进一步确认。

#### 红米 RMX2001（Mali-G76 MC4）

| 模式 | 采样次数 | Avg | Max | Min | Std Dev |
|--|--|--|--|--|--|
| **SSBO** | 268 | **7.13 ms** | 9.6 ms | 2.48 ms | **0.61 ms** |
| **Texture** | 272 | **7.05 ms** | 11.79 ms | ~0 ms | **0.72 ms** |

**结论：两种模式均值基本持平（差值 0.08ms，在噪声范围内），稳定性相当。**

---

### 场景 B：UV 球体（256 三角/实例，10,000 实例，总 2,560K 三角）

#### 华为 MGA-LX9（Mali-G51）

| 模式 | 采样次数 | Avg | Max | Min | Std Dev |
|--|--|--|--|--|--|
| **SSBO** | 128 | **13.24 ms** | 15 ms | 7 ms | **1.47 ms** |
| **Texture** | 163 | **13.83 ms** | 16.93 ms | 11 ms | **1.28 ms** |

**结论：重负载下两者均值接近（差值 0.59ms），场景 A 中的 5ms 差距基本消失。** 推测重负载时光栅化成为主瓶颈，SSBO 的固定 stall 开销被相对摊薄。需要注意的是，这并不代表该问题消失，而是被掩盖——场景越轻，SSBO 的劣势越突出。

#### 红米 RMX2001（Mali-G76 MC4）

| 模式 | 采样次数 | Avg | Max | Min | Std Dev |
|--|--|--|--|--|--|
| **SSBO** | 168 | **12.77 ms** | 15.03 ms | ~0 ms | **1.11 ms** |
| **Texture** | 195 | **12.87 ms** | 28.69 ms | 11.94 ms | **1.19 ms** |

**结论：均值持平（差值 0.10ms），但 Texture Max 达 28.69ms（SSBO 仅 15.03ms），存在偶发性严重帧停顿。** 推测是重负载下纹理采样引入了额外的 tile memory 压力所致；该现象在轻负载场景中未出现，不影响整体选型判断。

---

## 四、汇总对比

| 场景 | 设备 | SSBO Avg | Texture Avg | Avg 差值 | SSBO Max | Texture Max | 小结 |
|--|--|--|--|--|--|--|--|
| 120K 三角（Cube） | 华为 Mali-G51 | 11.12 ms | 6.13 ms | Texture 快 **5 ms** | 15.19 ms | 8.36 ms | Texture 明显占优 |
| 120K 三角（Cube） | 红米 Mali-G76 | 7.13 ms | 7.05 ms | 持平（0.08 ms） | 9.6 ms | 11.79 ms | 基本持平 |
| 2560K 三角（球体） | 华为 Mali-G51 | 13.24 ms | 13.83 ms | 持平（0.59 ms） | 15 ms | 16.93 ms | 基本持平 |
| 2560K 三角（球体） | 红米 Mali-G76 | 12.77 ms | 12.87 ms | 持平（0.10 ms） | 15.03 ms | 28.69 ms | Texture 偶发停顿 |

---

## 五、最终结论

**推荐采用 Texture（InstanceDataTexture）方案替代 UBO。**

| 维度 | 结论 |
|--|--|
| 功能可行性 | 两种方案均通过验证，Vulkan 1.0 核心能力，无需额外扩展 |
| 性能（轻负载，120K 三角） | Texture 在 Mali-G51 上快约 5ms；Mali-G76 上两者持平 |
| 性能（重负载，2560K 三角） | 两台设备均值持平；Mali-G76 上 Texture 存在偶发 Max 异常（28ms），但均值无劣势 |
| 容量提升 | 两种方案均可突破 UBO 16KB 限制，彻底消除 batch 拆分 |
| SSBO 风险 | Mali-G51 上存在约 5ms 固定开销，与实例数量无关，推测为 G51 SSBO 访问路径问题；多种植被并存时多个 SSBO 的累计开销尚未验证，存在进一步劣化的风险 |
| 改造成本 | 两种方案改动量相当 |

> **选择 Texture 的主要原因**：两台设备上 Texture 性能均不劣于 SSBO，Mali-G51 上明显更优。SSBO 在 G51 上的异常开销行为尚不明确，在多种植被并存的真实场景中可能进一步叠加，风险难以预估。Texture 方案行为符合预期、无异常开销，选型更稳妥。

---

## 六、UE HISM 改造方向

本次测试验证了 Texture 方案的手机端可行性，实际改造在 UE 的 HISM 渲染路径上进行：

| | 改造前（UBO） | 改造后（Texture） |
|--|--|--|
| 实例数据上限 | ~64 个/batch（UE 内 16KB） | 支持 10,000+ 实例单次 draw |
| Draw call 数（以 10,000 实例为例） | ~150 次 | **1 次** |
| 主要改动点 | — | 实例数据存储方式、Shader 读取方式、CPU 写入接口 |
