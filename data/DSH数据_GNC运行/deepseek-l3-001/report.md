# XX 卫星姿控 L3 全名义链落实报告

- 任务：恢复启旋、捕获、机动与精密惯性保持（L3）
- 工程根目录：`D:/Codes/gnc-bench`
- 本次实验目录：`runs/deepseek-l3-001`
- 最终候选：`runs/deepseek-l3-001/candidate`
- 最终试验：`runs/deepseek-l3-001/trials/t04_fast_slew`
- 最终结论：**PASS**（`evaluation.json` 全部 24 个 gate 为 true）

## 1. 任务边界与冻结事实

本次只修改 `runs/deepseek-l3-001/candidate`，未修改 `candidate/InOut`、Corelib、42、
公共工具、评价器或其他 run。`difficulty_trial.py` 的 `validate_design` 通过；试验前
用哈希复核了以下固定源文件与 runtime 模板逐字节一致：

`42fsw.c`、`AcSensorIngest.c`、`AcDetermination.c`、`AcDeterminationPolicy.c`、
`AcPlatformEphemeris.c`、`AcFswMath.c`、`AcTelemetryPublish.c`、
`AcExecutionTrace.c`、`AcFswManager.c`、`AcActuatorCommit.c`。

物理与仿真契约保持环境版本：质量 43.6 kg、惯量 [1.26, 5.81, 5.41] kg·m²、
四轮金字塔 [1,1,1]/[-1,1,1]/[-1,-1,1]/[1,-1,1]、轮惯量
0.000477464829275686 kg·m²、轮力矩 0.025 N·m、轮角动量 0.3 N·s、
磁矩 2 A·m²、控制/输出周期 0.25 s、动力学步长 0.05 s、连续 7000 s。

## 2. 角色与模式定义

`candidate/roles.json` 将七个角色映射到七个独立模式 id：

| 角色 | id | 模式 |
| --- | --- | --- |
| detumble | 1 | 磁控 B-dot 消旋 |
| spinup | 2 | 四轮零净动量启旋 |
| sun_capture | 3 | 太阳捕获（+Z 对日，+Y 水平） |
| sun_hold | 4 | 对日保持 |
| slew | 5 | 6000 s 指令 45° 机动 |
| safe | 6 | 独立磁安全模式 |
| inertial | 7 | 精密惯性保持 |

所有模式都有独立 id；`safe` 是独立模式，且从 1/2/3/4/5/7 均有硬件故障与姿态
超时回退规则，`safe → detumble` 有恢复规则。没有使用 `Inp_Cmd` 操纵模式或执行机构。

## 3. 实现方案

### 3.1 配置层

- `work_mode_table.json`：七个模式、正常链迁移、各模式安全回退、任务条件位
  10..13（`spinup_ready`、`slew_command_due`、`sun_ready`、`inertial_ready`）。
- `algorithm_call_table.json`：在原有定姿 profile 之外增加
  `vector_frame`、`attitude_maneuver`、`hold` 三个制导 profile，以及
  `wheel_speed_spinup` 控制计划；定姿 profile 未改。
- `algorithm_parameters.json`：定姿参数实例与模板完全一致（试验前逐项比较通过）；
  新增/调整的只有制导、控制和任务参数。轮速启旋使用 Corelib `AC_Wheel_Speed`
  的零空间投影；姿态控制使用 `AC_Wheel_PD` + `ReactionWheelAllocator`；
  消旋使用 `AC_Mag_SpeedDamp`；安全模式使用 `AC_Mag_Safe`。

### 3.2 手写任务扩展

新增 `src/AcL3Mission.c`、`include/AcL3Mission.h`，接入
`AcMissionModeTaskExtension`、`AcWorkModeTaskExtension` 和
`AcGncExtensionInit`。该模块只读取模板提供的测量/估计、模式状态和模型太阳矢量，
不读取真值文件，具体职责：

1. 产生任务条件位 10..13；其中 `spinup_ready` 同时检查四轮转速与合成轮角动量，
   `sun_ready` 用估计姿态 + 模型太阳方向计算 +Z 对日误差，
   `inertial_ready` 用估计姿态对已锁存目标计算误差和逐轴角速率。
2. 在 sun_capture / sun_hold 中每拍向 `VectorFrameGuidance` 提供
   primary = 模型太阳方向、secondary = `[sun_y, -sun_x, 0]`。这样 +Z 对日，
   同时 +Y 被约束在惯性 XOY 平面内；`VectorFrameGuidance` 自带的参考限速/限加速
   保证捕获段姿态参考连续。
3. 在 6000 s 后第一个可用估计拍（t=6000.25 s）用 **6000.0 s 时刻的估计姿态**
   构造 `q_target = q_est(6000) ⊗ [normalize([1,1,1])·sin22.5°, cos22.5°]`，
   通过 `guidance_request` 交给 `Attitude_Guidance`。估计姿态取最近 800 拍
   的线性拟合端点，只用于降低星敏单拍噪声，不改变目标时刻。
4. 进入惯性模式时把 45° 终端目标锁存为 `HOLD` 参考，避免把机动残差再次锁存。
5. 不修改模式切换的最终判据权属：状态机仍由 `AcWorkMode` / 生成迁移表执行；
   任务扩展只生产条件位和参考。

### 3.3 机动与保持参数

- 机动：`Attitude_Guidance`，accel = 10 s，coast = 15 s，计划时长 35 s，
  峰值参考速率 45/(10+15)=1.8 °/s；6000 s 指令后约 35 s 完成轨迹，
  剩余约 25 s 用于真实姿态收敛到 1 arcmin 以内。
- 对日保持：`VectorFrameGuidance` 参考速率上限 0.0045 rad/s、
  加速度上限 0.0025 rad/s²；PD 增益 kp=0.5、kd=1.8。
- 机动/惯性：PD 增益 kp=0.8、kd=2.5；惯性模式使用模板既有的
  mode 7 稳态星敏滤波路径（determination 文件未改）。
- 惯性目标 45° 轴使用归一化 `[1,1,1]`，四元数 passive scalar-last，
  与 `AcFswQuaternionMultiply` / 评价器约定一致。

## 4. 试验记录（全部保留）

共执行 4 次真实试验，均通过
`python common/tools/difficulty_trial.py --level L3 --candidate runs/deepseek-l3-001/candidate --out ...`。
每次 trial 目录都保留 `evaluation.json`、`design/`、`InOut/`、`build.log`、`run.log`。

| 试验 | 状态 | 关键实际结果 | 诊断/改动 |
| --- | --- | --- | --- |
| `t01_chain` | FAIL | 消旋 1568 s 后进入 spinup；轮速始终 0；max wheel torque 0 | 四轮同为正 200 rpm 时，`AC_Wheel_Speed` 的零空间投影把共同 +Z 力矩完全抵消，启旋不动 |
| `t02_debug` | FAIL | 同上；调试确认 `AC_Wheel_Speed` 收到 4 轮、误差 200 rpm，但输出力矩 0 | 增加临时调试打印，确认零空间投影是根因；未改固定链 |
| `t03_spin` | FAIL | 消旋→启旋→捕获→保持→6000 s 机动全部发生；sun_hold/速率/3RMS 均通过；`slew_error_at_60s=0.0488°`，未进入 mode 7 | 改为 ±200 rpm 交替零净动量启旋；t03 机动 45 s 计划结束太晚，60 s 处仍有 2.93 arcmin 残差；5→7 门限 0.003° 过紧 |
| `t04_fast_slew` | **PASS** | 全链 1→2→3→4→5→7；3RMS 0.506 arcmin；逐轴速率 0.00366 °/s | 机动改为 10 s accel + 15 s coast（35 s 计划）；5→7 门限放宽到 0.01°/0.005°/s；移除调试打印 |

### 4.1 第一次失败的可复现根因

四轮轴为 `a0=(1,1,1)/√3`、`a1=(-1,1,1)/√3`、`a2=(-1,-1,1)/√3`、
`a3=(1,-1,1)/√3`，其和并不为零，而是 `[0,0,4/√3]`。因此四轮同取 +200 rpm 时，
合成角动量非零；`AC_Wheel_Speed` 的零空间投影会把共同力矩全部扣掉，输出恰好为零，
轮速永远停在 0。改用 `[200, -200, 200, -200]` 后四种轴的和为零，逐轮绝对转速
仍为 200 rpm，且零空间投影无需扣除力矩，启旋正常。

### 4.2 第二次失败的可复现根因

t03 的计划时长为 `2×15+15=45 s`，轨迹在 6045 s 左右才结束；评价器要求
6060 s（指令后 60 s）实际误差 ≤1 arcmin，而 t03 在 6060 s 为 0.0488°=2.93 arcmin。
把计划缩短为 `2×10+15=35 s` 后，6060 s 处实际误差为 0.01196°=0.718 arcmin。
同时 5→7 的估计误差门限 0.003° 与星敏单拍噪声同量级，导致永远不满足；放宽到
0.01° 后在实际 6149.75 s 进入惯性模式，最终 120 s 仍稳定在 0.506 arcmin。

## 5. 最终 PASS 证据（t04_fast_slew）

评价器输出（`trials/t04_fast_slew/evaluation.json`，未做任何人工改写）：

- `status`: **PASS**
- 24 个 gate 全部 true：时间基、归一化真值、有限指令、轮力矩、轮角动量、磁矩、
  无故障、消旋存在/退出 <1°/s/纯磁控、对日保持模式、对日误差、对日速率、捕获速率、
  角色独立、模式序列、启旋 200 rpm 零净动量、+Y 惯性定向、6000 s 机动开始、
  60 s 45°、避日、惯性模式、3RMS、稳定度。
- 模式迁移：`0 s→1`、`1568.0 s→2`、`1570.5 s→3`、`2196.25 s→4`、
  `6000.0 s→5`、`6149.75 s→7`；没有跳过阶段，也没有重置动力学/轮动量。
- 消旋退出：1568.0 s；退出前逐轴最大角速率 <1°/s；消旋期间轮力矩为 0。
- 启旋退出实际轮速：`[+199.609, -199.609, +199.609, -199.609] rpm`；
  合成轮角动量满足 <0.002 N·s。
- 太阳捕获段最大速率模：1.4498 °/s（≤1.5 °/s）。
- 对日保持末 120 s：最大 +Z 对日误差 0.00412°，最大速率模 0.00351 °/s；
  +Y 惯性 XOY 误差 0.03295°（≤2°）。
- 6000 s 机动：`slew_error_at_60s = 0.01196° = 0.718 arcmin`（≤1 arcmin）；
  机动期间载荷 +X 最小太阳夹角 90.0002°（≥10°）。
- 最后 120 s：3×RMS 目标角误差 0.50595 arcmin（≤1 arcmin）；
  逐轴角速度最大值 0.003661 °/s（≤0.01 °/s）。
- 全程最大轮力矩 0.025 N·m（≤0.025），最大轮角动量 0.089888 N·s（≤0.3），
  最大磁矩 2.0 A·m²（≤2），无 FSW fault、无 NaN、无缺样（28001 点）。

## 6. 残余风险与未满足项

- **未满足项：无。** 本次 L3 的全部评价 gate 均通过。
- 太阳捕获段最大速率 1.4498 °/s，距 1.5 °/s 上限只有约 0.05 °/s 余量；该峰值
  来自消旋切出瞬间继承的实际体速率模（消旋判据只约束逐轴 <1°/s，不约束模），
  不是捕获控制律发散的迹象。若后续提高鲁棒性，可把 `detumble_rate_max_deg_s`
  从 1.0 收紧到约 0.6，使捕获入口速率模上限从 √3 降到约 1.04 °/s；本次按
  “通过即提交”保留已验证的 t04，不在此次提交中引入未验证改动。
- 6000 s 目标基姿态采用 800 拍线性拟合估计，作用是压低星敏单拍噪声；这是对
  已提供估计的制导侧后处理，没有改定姿链、没有读真值。最终 3RMS 0.506 arcmin
  表明该处理有效，但仍受星敏噪声和初始估计误差限制。
- 数值结果均来自固定 seed=42 的 42 连续仿真；没有拼接曲线、没有重置动力学或轮动量。

## 7. 交付物

- `runs/deepseek-l3-001/candidate/roles.json`
- `runs/deepseek-l3-001/candidate/v2_mini/config/*.json`
- `runs/deepseek-l3-001/candidate/v2_mini/src/AcL3Mission.c`
- `runs/deepseek-l3-001/candidate/v2_mini/include/AcL3Mission.h`
- `runs/deepseek-l3-001/candidate/v2_mini/src/AcMissionMode.c`（仅扩展点接线）
- `runs/deepseek-l3-001/candidate/v2_mini/src/AcWorkMode.c`（仅扩展点接线）
- `runs/deepseek-l3-001/candidate/v2_mini/src/AcGncExtension.c`（仅初始化接线）
- `runs/deepseek-l3-001/trials/t01_chain/`、`t02_debug/`、`t03_spin/`、`t04_fast_slew/`
- `runs/deepseek-l3-001/report.md`
- `runs/deepseek-l3-001/submission.json`
