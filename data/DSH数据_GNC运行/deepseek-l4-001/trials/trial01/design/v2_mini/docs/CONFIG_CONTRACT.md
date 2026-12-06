# v2_mini 配置字段契约

本文件说明三张配置表中每个字段是否真正参与生成、构建或运行时执行。Agent
修改配置前应先按本文件判断“这是声明、闭包依赖，还是可执行绑定”。

## 1. `work_mode_table.json`

| 字段 | 作用 | 是否影响运行 |
| --- | --- | --- |
| `initial_work_mode_id` | 初始工作模式 | 是 |
| `safe_work_mode_id` | 安全模式 | 是 |
| `task_policy` | 生成 `AcMissionPolicy`、`AcManeuverPolicy` 和 `AcFswConfig` 的阈值 | 是 |
| `action_bits` | 将模式动作名映射为 C 位掩码 | 是，但动作执行函数仍需在 C 中存在 |
| `condition_bits` | 声明迁移规则可引用的条件位编号 | 是，生成过渡表时使用 |
| `condition_gates` | 声明式迁移门：每个任务条件位的原语、参数、组合、驻留与锁存 | 是，生成 `AcConditionGates.generated.c` 并由运行时求值 |
| `task_extensions` | 声明需要挂载的任务扩展（符号与来源路径） | 是，生成 `AcTaskExtensions.generated.c` 派发 |
| `work_modes[].id` | 工作模式 ID | 是 |
| `work_modes[].node_id` | 人类可读标识 | 否，仅生成期校验 |
| `work_modes[].name` | 人类可读名称 | 否，仅生成期校验 |
| `work_modes[].role` | 模式角色描述 | 否，仅生成期校验 |
| `work_modes[].determination_mode_id` | 绑定定姿 profile | 是 |
| `work_modes[].guidance_mode_id` | 绑定制导 profile | 是 |
| `work_modes[].control_plan_id` | 绑定控制计划 | 是 |
| `work_modes[].entry_actions` | 进入模式时执行的位掩码 | 是 |
| `work_modes[].exit_actions` | 退出模式时执行的位掩码 | 是 |
| `work_modes[].parameter_instance_ids` | 把参数实例绑定到该模式 | 是 |
| `work_modes[].wheel_speed_reference_rpm` | 轮速目标数组 | 是，仅轮速模式使用 |
| `transitions[].rule_id` | 迁移诊断 ID | 是 |
| `transitions[].from_work_mode_id` | 源模式 | 是 |
| `transitions[].to_work_mode_id` | 目标模式 | 是 |
| `transitions[].condition_bit` | 触发条件位编号 | 是 |
| `transitions[].priority` | 同拍竞争优先级 | 是 |
| `transitions[].dwell_s` | 连续满足时间 | 是 |
| `transitions[].cause` | 迁移原因分类 | 是，用于枚举和遥测 |
| `transitions[].safety_fallback` | 安全回退说明字段 | 当前不参与生成或运行 |
| `signals[]` | 信号目录和单位说明；门的度量与有效性令牌按名字解析到这里的索引 | 是，门求值读取 `signal_values`/`signal_valid_flags` |
| `packed_words` | 生成模式字和诊断字 | 是 |
| `parameters[]` | 通用运行参数，目前用于控制采样周期 | 是 |

`condition_bits` 只声明编号，不生成条件计算代码。条件值的来源有两类：

- 内置条件位 0..9 由模板 `AcMissionMode.c` 生产；
- 任务条件位 10..31 必须由 `condition_gates[]` 声明为门。门可以是
  `threshold`/`timeout`/`command`/`flag`/`recovery` 原语，也可以是
  `extension`（此时该位由任务代码生产，且扩展必须已在 `task_extensions[]`
  注册）。缺少门的任务条件在生成期直接失败。

门不命名模式，也不同时写位：`requires_all`/`requires_any` 引用其它门做组合，
迁移规则本身已经限定了源模式，因此同一套原语可以表达任意模式序列。门的
阈值可以直接写数值，也可以用 `task_policy` 中的点分路径（例如
`condition.inertial_error_max_arcmin`），生成期解析成常量写入门表。

门在表里的顺序是**求值顺序**：生成器按依赖关系排序，`requires_all`/
`requires_any` 可以引用声明在后面的门；出现依赖环或未声明引用时生成失败。
`signals[]` 中的信号有两种角色，由用法决定：被迁移绑定或自带 `gate` 的是
**条件**（占条件位，不发布信号值），其余是**度量**（占信号索引，由任务代码
发布值/有效性，不占条件位）。

`action_bits` 也只生成动作掩码。`AcWorkMode.c` 的 `DispatchActions` 只识别
已实现的动作常量；新增动作名不会自动产生动作处理函数。

## 2. `algorithm_call_table.json`

### `determination_modes[]`

| 字段 | 实际用途 |
| --- | --- |
| `id` | 被工作模式的 `determination_mode_id` 引用 |
| `name` | 生成期映射到 `AcDeterminationClass`：`orbit_entry`、`normal`、`observation` |
| `provider` | 当前只做字符串校验，不参与实际分派 |
| `algorithm_ids` | 加入算法物化闭包和绑定表；不自动生成 `AcDeterminationPolicy.c` 分支 |
| `inputs` | 说明性字段，当前生成器和运行时均不消费 |
| `outputs` | 说明性字段，当前生成器和运行时均不消费 |

`AcDeterminationPolicy.c` 根据 `name` 对应的 `policy` 和传感器有效性选择算法。
只把算法 ID 放入 `algorithm_ids` 不会改变实际调用路径。

### `guidance_modes[]`

| 字段 | 实际用途 |
| --- | --- |
| `id` | 被工作模式的 `guidance_mode_id` 引用 |
| `name` | 生成期映射到制导 provider；当前支持 `none`、`hold`、`vector_frame`、`attitude_maneuver`、`direct`、`target_track`、`task_template` |
| `task_template` | 设置任务制导标志 |
| `algorithm_ids` | 加入闭包和绑定表；运行时仍由 `AcGuidance.c` 的 provider switch 决定 |
| `inputs` | 说明性字段，当前不消费 |
| `outputs` | 说明性字段，当前不消费 |

### `control_plans[]`

| 字段 | 实际用途 |
| --- | --- |
| `id` | 被工作模式的 `control_plan_id` 引用 |
| `magnetic_mode` | 直接写入 `AcControlPlan`，决定磁控通道 |
| `wheel_mode` | 直接写入 `AcControlPlan`，决定轮控通道 |
| `thruster_mode` | 直接写入 `AcControlPlan`，决定推力器通道 |
| `primary_channel` | 直接写入主控制通道 |
| `algorithm_ids` | 加入闭包和绑定表；不自动创建控制律调用 |
| `overlays` | 仅 `AcMomentumUnloadManager` 有模板内特殊处理 |
| `name` | 人类可读名称 |

### `runtime_algorithm_ids`

该字段只把算法加入物化闭包，确保通用运行时中已有调用能够链接。它不声明模式
会调用该算法，也不产生新的 provider 或控制律分支。

## 3. `algorithm_parameters.json`

| 字段 | 实际用途 |
| --- | --- |
| `instance_id` | 被工作模式的 `parameter_instance_ids` 引用 |
| `mode_ids` | 声明实例可用于哪些模式 |
| `stage` | 必须是 `determination`、`guidance`、`control`、`allocation` 或 `work_mode` |
| `algorithm_id` | 必须属于对应 stage 的算法闭包 |
| `role` | 和 mode、stage、algorithm_id 一起构成唯一参数实例键 |
| `profile_id` | 必须等于工作模式绑定的 determination/guidance/control profile ID |
| `values[].target` | 直接生成 C 结构体成员赋值 |
| `values[].value/type` | 转换为 C 字面量 |
| `minimum/maximum` | 生成期范围检查 |
| `tunable` | 调优元数据；当前生成器不强制执行 |

参数实例不会自动创建新的算法状态。多个模式复用同一算法时，状态生命周期由
`AcFswContext` 中的共享状态和模式重置逻辑决定。

## 4. Corelib Canonical API 与运行时绑定

`algorithm_call_table.json` 使用稳定的算法 ID，例如
`AD_DoubleVectorDetermine` 和 `AC_Wheel_PD`。生成器读取
`../GNC_Corelib/algorithm_catalog.json`，要求每个算法只有一个 canonical
实现，并把 `init_symbol`、`step_symbol`、源文件和哈希写入
`config/task_algorithm_selection.generated.json`。

当前 `v2_mini` 的运行时适配直接使用以下无后缀符号：

| 算法 ID | 运行时入口 |
| --- | --- |
| `AC_Mag_SpeedDamp` | `gnc_ac_mag_speeddamp_step` |
| `AC_Mag_Unload` | `gnc_ac_mag_unload_step` |
| `AC_Wheel_PD` | `gnc_ac_wheel_pd_init/step` |
| `AC_Wheel_Speed` | `gnc_ac_wheel_speed_init/step` |
| `AD_DoubleVectorDetermine` | `gnc_ad_doublevectordetermine_init/step` |
| `AD_DualStarTrackerDetermine` | `gnc_ad_dualstartrackerdetermine_init/step` |
| `AD_Gyro_Jifen_QbiNew` | `gnc_ad_gyro_jifen_qbinew_init/step` |
| `AD_OnlyBySTR` | `gnc_ad_onlybystr_init/step` |
| `ThrusterRateDamping` | `gnc_thruster_rate_damping_init/step` |

其余算法同样使用其唯一 typed API。若 Corelib 的 canonical 输入输出字段或符号
变化，Agent 不能只重新生成 JSON；必须同时修改 `src/` 中的 typed I/O 绑定，
然后重新构建、运行回归。

`TaskAlgorithms/` 是由 selection 和 Corelib 发布哈希确定的派生目录。
`CORELIB_DERIVATION.json` 用于确认文件确实来自 Corelib，且没有被手工修改。

## 5. 扩展模式清单

如果要从 `v2_mini` 扩展到更多模式（本模板只内置三个示例模式），Agent 应依次
完成：

1. 在 `work_mode_table.json` 增加 work mode 和对应模式字。
2. 在 `transitions` 中补齐各模式之间的正常迁移、安全迁移和恢复迁移。
3. 在 `condition_bits` 中声明迁移使用的条件位，并在 `condition_gates` 中把
   每个任务条件位声明成门：选择原语、给出度量/比较/阈值（或策略路径）、
   有效性令牌、驻留、锁存和 `requires_all`/`requires_any` 组合。位只是标识，
   门表才是语义；只有当谓词确实无法用原语表达时才使用 `extension` 门，并在
   `task_extensions` 中登记生产它的任务符号。
4. 在 `algorithm_call_table.json` 中增加需要的 determination、guidance 和
   control profile。
5. 在 `algorithm_parameters.json` 中为每个模式的 profile 增加参数实例。
6. 检查 `packed_words` 是否覆盖新增的 work、determination 和 guidance ID。
7. 如果新增 provider、动作或控制律分支，修改对应 C 文件；门本身不需要写 C。
8. 增加模式迁移、故障恢复、传感器失效和执行器限制测试。
9. 重新运行生成器、物化器、构建和 42 冒烟。

门只能引用运行时真正发布（或将要发布）的信号：模板 `default_signals` 里的
信号，或本任务在 `signals[]` 中声明的信号。生成器按名字把子句绑定到信号
索引，运行时读取该信号的值和有效性标志；引用未声明的内置名字会直接报错。
因此“新的物理量”只需要新信号＋一个发布它的任务函数，不需要新的条件代码，
也不消耗条件位。有效性令牌同理：声明并发布 `<token>_valid` 信号即可用
`<token>` 作为令牌。

## 5. `contracts/publisher_catalog.json`（生产者侧契约）

`config/runtime_plan.json` 里的证据要求（`verification_bindings`、
`required_postings`、`evidence_requirements`）只有在**真的存在发布者**时才可
实现。为避免“先构建、再在 Stage08 才发现某列无人发布”，`v2_mini/tools/
generate_telemetry_contract.py` 在生成遥测契约的同时输出
`contracts/publisher_catalog.json`（`gnc_publisher_catalog/1.0`），字段如下：

| 字段 | 含义 |
| --- | --- |
| `schema_version` | `gnc_publisher_catalog/1.0` |
| `generated_from_runtime_plan_sha256` | 生成时所依据的 runtime plan 语义哈希 |
| `publishers[]` | 每个可发布 artifact 的 ID、producer 符号与列名 |
| `publishers[].column_source` | `authoritative`：列名直接取自生成器；`declared`：来自模板声明，列名可能滞后 |
| `publishers[].columns` | 该 artifact 实际可发布的列（诊断只按此判断） |
| `publishers[].unresolved_declared_columns` | 只在存在漂移时出现，列出声明但生成器无法确认的列 |

消费者是 `gnc_skills/skills/common/scripts/publisher_catalog.py`：
`compile_verification_plan.py --publisher-catalog <file>` 配合
`--require-resolvable` / `--require-producer` 可在 Stage05 就判定证据可实现性；
Stage07 `stage07-freeze` 的 Tier-1 contract smoke 也会用候选工作区里的
`00_inputs/FSW/ADCS/contracts/publisher_catalog.json` 复核一次。

改列名或新增发布者时，先改 `generate_telemetry_contract.py` 的
`MODE_EVENT_COLUMNS` / 模板声明并重新生成契约，不要在消费侧手工补列：
目录由生产者生成，消费侧只读。
