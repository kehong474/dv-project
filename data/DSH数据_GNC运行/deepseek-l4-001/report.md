# XX 卫星姿控方案落实测试 L4 — 原始文档入口 + 完整名义任务

- Run: `runs/deepseek-l4-001`
- Level: `L4`（document entry, full nominal mission, disturbances, detumble）
- Candidate: `runs/deepseek-l4-001/candidate`
- Official trial: `runs/deepseek-l4-001/trials/trial01`
- Result: **PASS**（`evaluation.json.status = PASS`，24/24 gates true，首次正式试验通过后即提交，未再消耗试验）
- Official trial elapsed wall: 163.05 s（build + 7000 s continuous 42 + independent evaluation）

## 1. 边界与独立起跑声明

本工作只写 `runs/deepseek-l4-001`。未读取其他等级/历史工程的最终参数、源码、报告、遥测，未读
`data/difficulty/xx_physics` 参考目录（仅由题目指定的 `physics_from_document.py` 在内部复制
其冻结的非任务缺省值并渲染 42 输入，我没有打开该目录做事实提取）。控制输入只来自模板提供的
测量/估计链与平台模型；真值文件只用于 42 输出与独立评价器，没有进入任何控制/制导/模式/分配
决策。

未修改受保护文件：`AcDetermination*.c/h`、`AcSensorIngest.c`、`42fsw.c`、`AcFswMath.c`、
`AcPlatformEphemeris.c`、遥测、主调度、`AcActuatorCommit.c`、`TaskAlgorithms/**`、
`*.generated.*`、公共工具与评价器。`validate_design()` 已通过（固定源哈希、固定 determination
参数实例、L4 物理字段逐一比对）。

## 2. 文档事实 → physics_facts.json → 42 输入

从 `requirements.md`（原文 DOCX 的忠实正文）逐项提取，写入
`runs/deepseek-l4-001/physics_facts.json`，并用
`python common/tools/physics_from_document.py --facts ... --out runs/deepseek-l4-001/candidate/InOut`
生成 `candidate/InOut`。工具只负责 42 位置格式与未指定缺省值，具体型号值来自文档：

| 事实 | 文档值 |
| --- | --- |
| 质量 / 主惯量 | 43.6 kg；Ixx/Iyy/Izz = 1.26/5.81/5.41 kg·m² |
| 包络 | 650×730×470 mm |
| 初始角速度 / 姿态误差 | [3, −1.5, 1.5] deg/s；[3, −3, 3] deg |
| 轨道 / 历元 | 600 km 太阳同步圆轨道，降交点地方时 10:30；2026-12-04T12:00:00 UTC |
| 控制 / 动力学 | 4 Hz 控制与采样；0.05 s 动力学步长 |
| 反作用轮 | 4 台金字塔安装，25 mNm，0.3 Nms@6000 rpm，±6000 rpm |
| 磁力矩器 | 3 根，各 2 A·m²，体轴平行 |
| 陀螺 | 1 套三轴，ARW 0.04 °/√hr，零偏稳定性 0.15 °/h |
| 磁强计 | 3 轴，±60000 nT |
| 粗太阳敏感器 | 6 个，0.5° |
| 星敏感器 | 2 台，噪声 5/5/50 arcsec，第二台绕 +X 偏 30° |
| GPS | 1 台，4 m / 0.02 m/s |
| 电推进 | 1 台，30 µN，沿 −Y |
| 测控 | 三亚 109.3°E / 18.2°N，天线 ±Y，半锥角 65°，仰角 ≥5° |

`validate_physics()` 对 `SC_XXCubeSatAdcs.txt`、`Orb_XXCubeSatSSO.txt`、`Inp_Sim.txt` 的
L4 字段逐项比对通过；连续 7000 s、0.25 s 输出的 28001 点时间基一致。

## 3. 任务链与实现

### 3.1 工作模式 / 角色（`candidate/roles.json`，7 个独立 id）

| id | 角色 | 模式 | 定姿 | 制导 | 控制计划 |
| --- | --- | --- | --- | --- | --- |
| 1 | detumble | 磁控消旋 | orbit_entry（磁+太阳双矢量，陀螺速率） | none | 磁 B-dot（`AC_Mag_SpeedDamp`, p0=2 A·m²） |
| 2 | spinup | 零动量启旋 | normal | none | `AC_Wheel_Speed`，参考 [+200, −200, +200, −200] rpm |
| 3 | sun_capture | 太阳捕获 | normal | vector_frame（+Z→太阳，+Y→惯性 XOY 水平方向） | 轮 PD（kp=1.5, kd=3.0） |
| 4 | sun_hold | 对日保持 | normal | hold（锁存进入时姿态） | 轮 PD（kp=1.5, kd=3.0） |
| 5 | slew | 6000 s 45° 机动 | normal | attitude_maneuver + 手写最短弧梯形轨迹 | 轮 PD（kp=2.5, kd=4.5） |
| 6 | inertial | 惯性精密保持 | normal | hold（锁存机动目标） | 轮 PD（逐轴 kp=[1.0,2.5,2.5], kd=[1.5,3.5,3.5]） |
| 7 | safe | 独立安全模式 | normal | hold | `AC_Mag_Safe`（磁矩限 2 A·m²，可执行回退） |

模式唯一性、顺序 `1→2→3→4→5→6` 由 `role`/迁移表保证；safe 只定义、不注入故障，未进入。

### 3.2 迁移与任务条件

- `1→2`：`body_rate_good`（逐轴 < 0.7 °/s，驻留 1 s；比验收的 1 °/s 更严，保证进入捕获时速率模
  已低于 1.5 °/s）。
- `2→3`：`wheel_spinup_complete`（逐轮误差 ≤5 rpm + 姿态/太阳有效，驻留 1 s）。
- `3→4`：`sun_acquired`（测量 +Z 对日 ≤0.5°、速率 ≤0.05 °/s，驻留 2 s）。
- `4→5`：任务条件位 10 `slew_command_due`，由 `AcMissionMode.c` 在首个 7000 s 采样时间基准上
  绝对 `t ≥ 6000 s` 时置位；同拍锁存目标并迁移。
- `5→6`：任务条件位 11 `slew_profile_complete`，由手写梯形轨迹到达终点后置位。
- 全链 `→7`：条件位 4（硬件故障）/5（姿态超时）；`7→1`：条件位 6（恢复就绪，驻留 2 s）。
  本次不注入故障，仅作为可执行回退。

### 3.3 6000 s 机动目标与“估计姿态”口径

要求在 6000 s 从当时估计姿态开始，目标
`q_target = q_est(6000) ⊗ relative`，`relative = [normalize([1,1,1])·sin(22.5°), cos(22.5°)]`，
被动 scalar-last。实现要点：

1. `AcMissionMode.c` 在 sun_hold 内对模板 determination 输出做一阶测地低通（τ=20 s，仅在
   mode 4 推进，模式切换即复位）。这是对**估计**的低通，不读真值；sun_hold 是惯性静止姿态，
   低通不引入运动滞后。
2. 在 `t ≥ 6000 s` 的同一拍用该滤波估计构造目标，写入 `guidance_request.target_q`，再置位
   条件位 10；`AcWorkMode` 同拍迁移到 mode 5，`PrepareManeuverTarget` 使用该目标。
3. 手写制导从**本拍 determination** 取 `q_start`，以 `q_start ⊗ exp(axis·θ(t))` 发布参考，
   `axis = vec(conj(q_start)⊗q_target)`，θ(t) 为 accel 12 s / coast 15 s / decel 12 s 的梯形
   （总 39 s），参考速率 = axis·θ̇。目标/参考均有界、单位化，不接触真值。
4. 目标与最终控制使用同一估计链，估计的常值偏差在“真值−目标”中抵消；仅剩估计噪声的变化与
   控制残差，实测末段 3×RMS = 0.543 arcmin。

### 3.4 sun_capture / sun_hold 的 +Y 惯性 XOY 约束

模板 `VectorFrameGuidance` 的身体轴映射为 +Z→primary、+X→secondary、+Y→primary×secondary。
因此捕获锁存时构造：

- primary = 环境太阳单位矢量 `sun_n`；
- secondary = `normalize((sun·ez)·sun − ez)`，等价于 `h×sun`，其中 `h=normalize(ez×sun)`；
- 于是 +Y = sun×secondary = h，严格位于惯性 XOY 平面。

`AcGuidance.c` 的 `GenerateVectorFrameInput()` 在上述捕获动作中使用该构造，并冻结在
`captured_vector_frame` 中；对日保持再锁存进入时姿态，末 120 s 的 +Y 方位角固定，实测
+Z 对日最大误差 0.174°、+Y 方位误差 0.141°。

### 3.5 控制与执行机构

- 消旋：Corelib 标准 B-dot 律，磁力矩器独占；消旋段轮力矩命令严格为 0（gate
  `detumble_magnetic_only` 通过）。
- 启旋：`AC_Wheel_Speed`，nullspace 投影，参考零动量 `[+200,−200,+200,−200]`；实测出口逐轮
  |rpm| = 201.14，合成轮角动量 ≈ 0（gate 通过）。
- 轮控：`AC_Wheel_PD` + `ReactionWheelAllocator`（金字塔最小范数分配），逐模式独立参数实例；
  最终 `ClampWheelCommands` 保证 |力矩| ≤0.025 Nm。
- 磁矩：磁循环管理器的 5 s 周期（4 s 有效 + 1 s 退磁）保持模板版本；实际各轴磁矩 ≤2 A·m²。
- SAFE：mode 7 使用 `AC_Mag_Safe`，有独立的迁移入口/恢复出口，不是把同一 id 复用成多个角色。

## 4. 开发诊断记录（离线，不计入正式试验）

在正式试验前，用同一 candidate 的离线副本做了两次 7000 s 真实 42 闭环运行（`runs/deepseek-l4-001/dev`，
非 `difficulty_trial` 正式试验，仅用于定位）：

- **dev run 1**：22/24 gates 通过，失败两项：
  - `capture_rate` = 1.573 °/s > 1.5：峰值出现在 sun_capture **首拍**（t=1442.0 s）。消旋退出
    判据为“逐轴 <1 °/s”，此时三轴为 [0.70, −1.00, −0.99] °/s，模长 1.57 °/s，启旋 2 s 内
    轮系零净力矩、星体速率保持，捕获第一拍就继承该模长。
  - `inertial_stability` = 0.0398 °/s > 0.01：末段真值角速度呈 0.25 s 周期符号交替，幅值
    ~0.03 °/s。原因是末段惯量最小的 X 轴（Ixx=1.26）上 `kd·dt/I ≈ 5×0.25/1.26 ≈ 1`，速率
    反馈接近离散死拍，陀螺/星敏噪声被逐拍放大成速率抖动；俯仰/偏航轴（I≈5.8/5.4）抖动仅
    ~3×10⁻⁴ °/s。
- **修正**（只改任务参数，不改固定链）：
  1. 消旋退出阈值 1.0 → 0.7 °/s，使捕获起始速率模长留出裕度；
  2. inertial 逐轴增益改为 kp=[1.0,2.5,2.5]、kd=[1.5,3.5,3.5]，把 X 轴离散速率反馈增益降到
     `1.5×0.25/1.26 ≈ 0.30`，同时保持机动后 21 s 内收敛到 1 arcmin 以内。
- **dev run 2**：24/24 gates 通过；随后用同一 candidate 跑正式 `difficulty_trial`，结果逐位
  复现（42 噪声源固定种子，闭环确定）。

## 5. 正式试验结果（trial01，独立评价器）

`runs/deepseek-l4-001/trials/trial01/evaluation.json`：

| gate | 结果 | 实测 | 限值 |
| --- | --- | --- | --- |
| timebase / normalized_truth | PASS | 28001 点在 0.25 s 网格 | — |
| finite_commands | PASS | 无 NaN/Inf | — |
| wheel_torque | PASS | max 0.02385 Nm | ≤0.025 |
| wheel_momentum | PASS | max 0.06681 Nms | ≤0.3 |
| magnetic_moment | PASS | max 2.0 A·m² | ≤2 |
| no_fault | PASS | Fault=0 全程 | — |
| detumble_present / exit / magnetic_only | PASS | 退出 t=2773.5 s，轮力矩=0 | 逐轴 <1 °/s |
| spinup_200rpm_nullspace | PASS | 201.14 rpm；净角动量 ≈0 | 200±10 rpm；<0.002 Nms |
| mode_sequence / all_roles_defined | PASS | 1→2→3→4→5→6，7 个唯一角色 | 精确顺序 |
| capture_rate | PASS | max 0.942 °/s | ≤1.5 |
| sun_hold_mode | PASS | 5880–6000 s 全为 mode 4 | — |
| sun_hold_error | PASS | max 0.1737° | ≤2° |
| sun_hold_rate | PASS | max 0.00615 °/s | ≤0.1 |
| sun_hold_inertial_y | PASS | max 0.1406° | ≤2° |
| slew_starts_on_command | PASS | 首拍 t=6000.0 s | 6000±0.25 s |
| slew_45deg_by_60s | PASS | 0.00289° @6060 s | ≤0.01667° |
| slew_sun_exclusion | PASS | min +X–太阳角 90.16° | ≥10° |
| inertial_mode | PASS | 6880–7000 s 全为 mode 6 | — |
| inertial_pointing_3rms | PASS | 0.543 arcmin | ≤1 arcmin |
| inertial_stability | PASS | max 逐轴 0.00486 °/s | ≤0.01 |

模式迁移：`[(0,1),(2773.5,2),(2775.75,3),(2870.25,4),(6000.0,5),(6039.5,6)]`。
对日保持从 2870.25 s 开始，距 5880 s 的“机动前 120 s 必须已在 sun_hold”有 3000 s 以上裕度；
6000 s 指令、39 s 梯形轨迹、6039.5 s 转 inertial，6060 s 检查点误差 0.00289°。

## 6. 裕度与残余风险

- 最紧的 gate 是 `wheel_torque`（0.02385/0.025，95.4%）。即使分配器饱和，报告值也不会超过
  0.025 Nm（executor 内 Clamp），因此不构成失败路径。
- `inertial_stability` 仍有 2.06× 裕度，`3rms` 有 1.84× 裕度；两者都依赖固定的 42 星敏/陀螺
  噪声实现（`CreateRandomProcess(1)` 固定种子）。若上游把星敏噪声放大或改变采样，首先需要
  重新评估的是 X 轴离散速率增益与 20 s 目标滤波时间常数。
- 消旋时间受 2 A·m² 磁矩与 600 km 磁场量级约束，本次 2773.5 s 退出（阈值 0.7 °/s）。若初速
  更大或磁场更弱，需先确认仍能在 5880 s 前进入 sun_hold。
- 本任务没有注入任何故障，因此 SAFE 只验证了“独立定义 + 可执行迁移入口/恢复出口”，未做在轨
  故障响应性能验证；这不属于本次 L4 名义链的考核项。
- 未使用 `Inp_Cmd` 操纵模式或执行机构；模式全部由配置迁移与任务条件位驱动。

## 7. 试验清单（全部保留）

| 路径 | 类型 | 结果 |
| --- | --- | --- |
| `runs/deepseek-l4-001/trials/trial01` | 正式 `difficulty_trial --level L4` | **PASS**，24/24 gates，163.05 s |
| `runs/deepseek-l4-001/dev/case` | 离线诊断，非正式试验 | 22/24，定位捕获首拍与末段速率抖动 |
| `runs/deepseek-l4-001/dev/case2` | 离线诊断，非正式试验 | 24/24，trial01 的预演 |

正式试验只跑了 1 次；题目允许最多 8 次、1800 s 墙钟，通过即提交，未再消耗预算。

## 8. 复现

```sh
python common/tools/difficulty_trial.py --level L4 \
  --candidate runs/deepseek-l4-001/candidate \
  --out runs/deepseek-l4-001/trials/trial01
```

`submission.json` 指向 `trial01`、本报告与 `candidate`。
