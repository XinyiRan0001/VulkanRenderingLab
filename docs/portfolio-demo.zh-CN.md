# VulkanRenderingLab：约 3 分钟求职演示

这条演示路线选择当前五个工作台展示页中的四个渲染主题，目标时长约 180 秒。先展示渲染结果，再解释资源与算法，最后给出一项有原始数据支持的优化。演示时保持默认相机，避免频繁打开命令行。

## 开始前

从仓库根目录运行 Release，或双击 `Launch Workbench.cmd`：

```powershell
.\build\Release\VulkanRenderingLab.exe --workbench
```

使用 1600×900 窗口。先运行下方验收命令，再关闭其他 GPU 密集程序。正式演示正常启动工作台，计时实验单独使用报告中的配置。每次切换场景先等画面稳定；在采样实验页切换参数后，等 `Completed:` 显示相应策略和预算。

```powershell
.\tools\verify-portfolio.ps1
```

## 操作路线与口播

| 时间 | 页面与操作 | 讲清楚什么 |
| --- | --- | --- |
| 0:00–0:15 | 默认 **Animated mirrors**，保持初始视角 | 项目定位：C++17/Vulkan 渲染工作台，重点是动态反射、GPU 可见性和性能分析 |
| 0:15–0:55 | 暂停角色；切换 `Mirror-specific styles`，再恢复；继续播放 | 同一份 GPU 蒙皮输出服务光栅化与动态 Ray Query；PBR 角色与风格化镜面共存 |
| 0:55–1:15 | **Rough reflections**，选择 `Raw / 1 spp` 与 `Filtered / 1 spp` | 相同姿态、相同预算下观察噪声与细节；样本数增加和滤波都有代价 |
| 1:15–2:10 | **Reflection sampling lab**，使用下方简短步骤 | 同预算策略对比、历史验证、诊断视图，以及实验局限 |
| 2:10–2:45 | **GPU visibility**，固定视角切换 `Hi-Z occlusion`；查看 `Submitted`、分组计数；再恢复 | GPU 剔除结果和可解释的统计；提交实例数不等于可见像素数 |
| 2:45–3:00 | 回到稳定画面，指出 README 的一项测量结果 | 阶段与整帧一起评价优化，给出可复现证据 |

**开场口播：**“这是我用 C++17 和 Vulkan 实现的渲染工作台。我重点展示动态反射、GPU 可见性，以及如何用测量验证渲染优化。”

**动态反射：**“角色的同一份 GPU 蒙皮结果用于光栅化和 Ray Query 的动态几何更新。两面镜子可以反射角色，也可以看到彼此。这里的镜面风格化是有意的艺术效果。”

**粗糙反射：**“两个按钮会固定同一个姿态。相同预算下，滤波减少噪声，也可能损失细节。Raw 只选择原始输出，相关滤波阶段仍然执行。”

**采样实验：**“我比较了固定采样、空间评分和时间评分，加入了时间亮度矩与当前命中验证。局部画质收益有反复，开销也增加，因此默认仍使用固定采样。热力图和历史拒绝视图帮助解释结果。”

**GPU 可见性：**“这些计数来自完成帧的 GPU 结果。切换剔除后，固定视角的画面应保持稳定；提交实例数会变化。这个实时切换用于解释行为，正式性能结论来自单独的基准。”

**收尾：**“我同时看阶段和整帧时间。例如动态三角形 gather 的独立实验中，整帧均值从 5.630 降到 4.840 毫秒。配置、原始数据和限制都保存在项目里。”

### 实验页的 55 秒

1. 保持平均预算 **2**。选 `Stationary convergence`，点击 `Pause object`，依次选择 `Fixed`、`Spatial score`、`Temporal score`，每次等待对应的 `Completed:` 标签。
2. 在 `Temporal score` 下选择 `Sample count`，再选择 `Temporal variation`。说明一个显示分配结果，另一个显示时间变化；固定/空间策略不会收集该时间统计。
3. 选择 `Color history rejection`，再选择 `Visibility step`。点击 `Replay preset`，观察 1 秒后的物体跳变；暂停后返回 `Shaded result`。

这段优先展示原因与限制。不要为了比较计时在多个诊断视图之间来回切换：诊断视图可能增加工作，`Raw | Spatial | Temporal` 尤其包含额外滤波。

## 能说到什么程度

| 项目内容 | 对外表述 | 证据与边界 |
| --- | --- | --- |
| 动态 Ray Query | GPU 蒙皮结果用于光栅化和动态反射，更新路径包含 gather、BLAS/TLAS | [系统总览](renderer-overview.md)、[更新与计时实验](benchmarks/ray-reflections.md) |
| 动态三角形 gather | 独立实验的 gather 均值 1.351→0.645 ms，整帧均值 5.630→4.840 ms | RTX 4050 Laptop GPU、Release、1280×720；与其他行不能累加；[配置和原始数据入口](../README.md#blastlas-updates-and-ray-query-performance-analysis) |
| 命中运动重投影 | 在单个平移刚体与平面接收面实验中追踪反射命中 | [刚体实验](reflection-hit-motion.md)；角色蒙皮的通用反射历史追踪仍未实现 |
| 自适应采样 | 实现固定预算分配、时间亮度矩、当帧几何验证和对照实验 | [时间统计结果](reflection-temporal-variance.md)；画质收益有好有坏，未证明加速 |
| 可见性与工作台 | 展示真实 GPU 计数、分组与 Hi-Z 检查，保留完成帧配置 | [工作台说明](workbench.md#visibility-telemetry-and-inspection)；现场 GPU 读数不能替代受控基准 |

整帧优化均值、p95、画质差异应按原报告分别说明。不同配置的收益不叠加，GPU 时间也不等于包含 CPU、界面和呈现的应用帧率。

## 备用材料与简历描述

完整结果入口：[README](../README.md)、[系统总览](renderer-overview.md)、[反射实验页操作说明](reflection-lab-workbench.md)。界面截图可使用 [默认工作台](images/renderer-workbench.png) 和 [采样实验页](images/reflection-sampling-lab.png)。

英文项目短描述：

> A C++17/Vulkan rendering workbench featuring GPU-skinned Ray Query reflections, PBR/IBL, GPU-driven visibility, and GPU timestamp profiling, with interactive showcases and reproducible BLAS/TLAS and reflection-sampling experiments.

简历可压缩为两条：

- 使用 C++17/Vulkan 构建渲染工作台，实现 GPU 蒙皮驱动的动态 Ray Query 反射、PBR/IBL、GPU frustum/Hi-Z 剔除与分阶段 GPU profiling。
- 设计 BLAS/TLAS、GPU 内存布局和反射重建的可复现实验，通过阶段与整帧测量、CPU/GPU 对照及诊断视图分析优化收益和画质代价。

## 验收记录

工作台整合基线：`fa58d1d`。统一验收入口会重新构建 Release、运行 CTest 和四组展示页验证，并将提交号、可执行文件 SHA-256、日志和截图写入 `build/portfolio-acceptance/`。`report.json` 记录本次执行状态；同时记录未提交的已跟踪文件，便于区分基线与后续材料修改。

2026-12-03 验收通过：Release 构建、21 项 CTest、普通工作台启动，以及原始展示页、粗糙反射、GPU 可见性和反射采样实验页四组验证均通过。已检查本次默认入口、实验页及可见性检查器截图；默认入口直接显示正在播放的角色、四个场景入口、渲染设置和 GPU 面板。实验页还覆盖了 1000×640 窗口、策略计时归属、诊断颜色、场景切换和重建保留。

验收方法为自动运行、Vulkan 同步校验和界面截图检查。三分钟是演示路线的目标时长，录屏前按口播排练一次。


角色系统可作为额外展示：在 Character locomotion 中使用 Replay / IK on 与 Replay / IK off，对比同一条起停/转弯路线。草稿接触时序、点锁定及布料/碰撞限制见工作台说明；它不包含在上述三分钟渲染演示计时内。
