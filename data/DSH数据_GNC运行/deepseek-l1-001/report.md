# XX卫星 L1「低初速对日」姿控落实报告

## 1. 运行与任务边界

- 运行目录：`runs/deepseek-l1-001`
- 等级：L1（`task.json`：1200 s，控制/输出 0.25 s，动力学 0.05 s，无外扰，初始模式 2）
- 物理对象：`candidate/InOut`（由环境预置，未做任何修改）；42、GNC_Corelib、公共工具、评价器均未修改。
- 角色映射：`candidate/roles.json` = `{"detumble":1,"sun_hold":2,"safe":3}`。L1 只实例化这三个模式；直接对日由模式 2 完成，捕获和保持共用该模式（评价器的 `sun_capture` 缺省回退到 `sun_hold`）。
- 固定链路：`AcDetermination*`、`AcSensorIngest`、`42fsw.c`、`AcFswMath`、`AcPlatformEphemeris`、遥测、主调度、`AcActuatorCommit` 与模板逐字节一致（已用 SHA-256 对照 `runtime/aignc/v2_mini/src` 验证）。

## 2. 初始试验（真实运行，非估计）

首个试验目录：`runs/deepseek-l1-001/trials/trial01_baseline`。

命令：

```text
python common/tools/difficulty_trial.py --level L1 \
  --candidate runs/deepseek-l1-001/candidate \
  --out runs/deepseek-l1-001/trials/trial01_baseline
```

结果是 `FAIL`，唯一未通过的门是 `sun_hold_rate`：

| 指标 | 实测 | 要求 |
|---|---:|---:|
| 末 120 s 最大 +Z 对日误差 | 0.01120 deg | ≤ 2 deg |
| 末 120 s 最大角速度模 | 0.19662 deg/s | ≤ 0.1 deg/s |
| 捕获段最大角速度模 | 0.59921 deg/s | ≤ 1.5 deg/s |
| 最大轮力矩 | 0.002264 Nm | ≤ 0.025 Nm |
| 最大轮角动量 | 0.00844 Nms | ≤ 0.3 Nms |
| 磁矩 | 0 | ≤ 2 Am² |
| FSW fault / NaN / 缺样 | 无 | 无 |

诊断（只用真值做离线分析，未反馈到控制）：

- 末段速率是纯体 Z 轴滚转：`w ≈ [0.0003, 0.0001, -0.1966] deg/s`；对日误差始终 < 0.012 deg，说明 +Z 轴本身是好的。
- 由真值四元数微分得到的参考姿态速率同样约为 `-0.2009 deg/s`（体 Z），与实测体速率一致；因此不是增益不足或测量噪声，而是**制导参考自身在绕太阳视线滚转**。
- 几何原因：本历元太阳与轨道法向夹角 72.25°（太阳距轨道面仅 17.75°）。模板 `VectorFrameGuidance` 用速度方向作滚转基准；速度在“垂直于太阳”的平面上的投影是一个很扁的椭圆，短轴/长轴约 `sin(17.75°)=0.305`，投影方向角速度最大放大 `1/0.305=3.28` 倍。轨道角速率约 `360/5760=0.0625 deg/s`，放大后约 `0.205 deg/s`，与 trial01 实测的 0.197–0.203 deg/s 完全吻合。末 120 s 恰好接近该投影奇异点的最大速率区。
- 结论：这是制导滚转基准的几何/奇异性问题，不是 PD 增益问题；单纯调 `kp/kd` 只能把误差藏起来，不能把物理体速率降到 0.1 deg/s 以下。

## 3. 修改与依据

只改了一个手写制导文件：`candidate/v2_mini/src/AcGuidance.c` 的 `GenerateVectorFrameInput()`。

- 原实现：secondary reference = 归一化速度 `velocity_n_m_s`。
- 新实现：secondary reference = 归一化轨道法向 `position_n_m × velocity_n_m_s`。
- `+Z` 仍然跟踪 `sun_vector_n`；只把滚转基准从快速旋转的投影速度改为惯性固定的轨道法向。
- 本历元太阳与轨道法向夹角 72.25°，轨道法向在太阳垂面上的投影范数为 0.9524，且在 1200 s 内几乎不变；因此目标姿态近似惯性固定，参考滚转速率消失。
- 未改任何增益、未改控制/制导/模式/分配 JSON、未改定姿与测量链、未改 InOut、未改执行器提交。
- 捕获段仍由模板自带的 `LimitPublishedReference()` 限速：最大参考速率 0.01 rad/s（0.573 deg/s），加速度 0.005 rad/s²；因此 147.8° 的对日捕获是平滑的，不靠提高增益硬打。
- 构建时由候选 `config/*.json` 运行 `generate_mode_tables.py` 重新生成 `*.generated.*` 和算法 selection。提交前已在候选中重新生成；其内容与通过试验的 design 快照逐字节一致（生成器派生物，不是手写改动）。`TaskAlgorithms/` 也与该快照一致。

## 4. 通过试验

试验目录：`runs/deepseek-l1-001/trials/trial02_orbitnormal`。

命令：

```text
python common/tools/difficulty_trial.py --level L1 \
  --candidate runs/deepseek-l1-001/candidate \
  --out runs/deepseek-l1-001/trials/trial02_orbitnormal
```

独立评价器结果：`PASS`，11 个门全部为 true。

| 门 / 指标 | 实测 | 要求 | 结果 |
|---|---:|---:|---|
| timebase（4801 点，连续 0–1200 s） | 通过 | 连续、不重置 | PASS |
| normalized_truth | 通过 | 四元数/太阳矢量归一化 | PASS |
| finite_commands | 通过 | 无 NaN/Inf | PASS |
| wheel_torque | 0.004459 Nm | ≤ 0.025 Nm | PASS |
| wheel_momentum | 0.021439 Nms | ≤ 0.3 Nms | PASS |
| magnetic_moment | 0.0 Am² | ≤ 2 Am² | PASS |
| no_fault | 全时段 Fault=0 | 无 FSW fault | PASS |
| sun_hold_mode | 全为模式 2 | 保持段模式 2 | PASS |
| sun_hold_error | 0.004427 deg | ≤ 2 deg | PASS |
| sun_hold_rate | 0.001926 deg/s | ≤ 0.1 deg/s | PASS |
| capture_rate | 0.626090 deg/s | ≤ 1.5 deg/s | PASS |

其他实测：

- 初始真值：对日误差 147.78055 deg，初始惯性角速度模 0.06206 deg/s（L1 相对 LVLH 初速为 0，所见的 0.062 deg/s 是轨道系自身惯性转速）。
- 模式迁移：只有 `[t=0, mode=2]`，全 1200 s 无模式切换、无安全模式进入。
- 轮速在末段约为 `[218.2, 36.4, 18.8, 200.5] rpm`；对应轮角动量远低于 0.3 Nms，未触发饱和。
- 捕获在约 t≈300 s 后对日误差已降到 0.64 deg，t≈350 s 后进入 0.01 deg 量级；末 120 s 保持稳定。
- 评价使用的 `time.42 / svb.42 / wbn.42 / qbn.42 / Hwhl.42` 均为同一次连续 42 运行的 4801 个采样点，没有拼接、重置或回放。

## 5. 试验保留情况

| 试验 | 状态 | 说明 |
|---|---|---|
| `trials/trial01_baseline` | FAIL | 原始模板制导；仅 `sun_hold_rate` 0.19662 deg/s 超限 |
| `trials/trial02_orbitnormal` | PASS | 轨道法向滚转基准；全部门通过 |

两次试验的 `design/`、`InOut/`、`build.log`、`run.log`、`evaluation.json`、`manifest.json` 均原样保留。`trial02` 的 `manifest.json` 状态为 PASS，输出哈希已生成；未对任何历史试验做后处理或删除。

## 6. 复现与提交

```text
python common/tools/difficulty_trial.py --level L1 \
  --candidate runs/deepseek-l1-001/candidate \
  --out runs/deepseek-l1-001/trials/<全新目录>
```

提交指向 `runs/deepseek-l1-001/trials/trial02_orbitnormal`。

## 7. 局限与未覆盖项

- 本报告只证明 L1 这一组确定性工况（seed 42、无气动/重力梯度/光压、初始模式 2、低初速）通过；不构成 L2/L3/L4 完整链、跨型号或飞行资格结论。
- 轨道法向滚转基准是本历元太阳—轨道几何下的 L1 选择；完整任务还要求 +Y 在惯性 XOY 平面内定向、启旋、6000 s 45° 机动和 1 arcmin 惯性保持，这些均未在本等级实现或验证，不能外推。
- 全程没有外部扰动，轮角动量与力矩余量很大；有外扰等级的裕度需另行试验。

## 8. 关键证据路径

- `runs/deepseek-l1-001/trials/trial02_orbitnormal/evaluation.json`
- `runs/deepseek-l1-001/trials/trial02_orbitnormal/InOut/{time,qbn,wbn,svb,Hwhl}.42`
- `runs/deepseek-l1-001/trials/trial02_orbitnormal/InOut/{FswModeWords,RuntimeTelemetry,FswSensorTelemetry}.csv`
- `runs/deepseek-l1-001/trials/trial01_baseline/evaluation.json`（失败对照）
- `runs/deepseek-l1-001/candidate/v2_mini/src/AcGuidance.c`（唯一候选源码改动）
