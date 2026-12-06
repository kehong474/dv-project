# v2_mini 自定义控制任务入口

本文件固化 `v2_mini` 的 Agent 工作方式：以自定义控制任务为主线，先判断现有
Corelib 控制算法和模板扩展点能否完成任务，再决定修改 JSON、手写控制逻辑或
新增任务模块。

## 1. 必读顺序

按以下顺序建立任务理解：

1. `README.md`：模板边界、三个工作模式、构建和运行入口。
2. `docs/AGENT_USAGE.md`：任务流程、输出解释和评价指标。
3. `docs/CONFIG_CONTRACT.md`：三张 JSON 配置表的字段语义。
4. `docs/BUILD_PIPELINE.md`：生成器、物化器和手写代码的先后关系。
5. `docs/CORELIB_ADAPTATION.md`：Corelib canonical API、适配层和扩展点。
6. `../GNC_Corelib/README.md`：Corelib 的范围、构建和 API 原则。
7. `../GNC_Corelib/contracts/public_api_contract.md`：单位、坐标系、状态和失败语义。
8. `../GNC_Corelib/docs/algorithm-mapping.md`：37 个算法的 ID、入口符号、源码和测试位置。
9. `config/work_mode_table.json`：模式、迁移、条件和任务阈值。
10. `config/algorithm_call_table.json`：定姿、制导、控制计划和算法闭包。
11. `config/algorithm_parameters.json`：模式参数实例。
12. `TEMPLATE_MANIFEST.json`：Stage 06 可绑定的 capability、condition、
    signal、entry-action、Corelib algorithm 和 parameter-target 契约。

只有需要修改调度阶段、错误处理或阶段顺序时，才读取
`src/AcFswManager.c` 全文。其余任务先使用本文件和上述文档定位，不读取无关源码。

## 2. 自定义控制任务判定

进入本步骤前，Agent 必须已经完成上一节的 Corelib 导航阅读，并针对候选算法读取
对应的 canonical 头文件。只读 v2_mini 文档只能判断模板结构，不能判断 Corelib
是否已经提供所需控制律。

先把需求归入以下一种情况：

| 情况 | 处理方式 |
| --- | --- |
| 现有 Corelib 控制律可满足，只需改参数 | 修改 `algorithm_parameters.json`，重新生成和构建 |
| 现有 Corelib 控制律可满足，但运行时没有调用 | 先在 `algorithm_call_table.json` 加入算法闭包，再在 `src/` 适配调用 |
| Corelib 没有对应控制律，或需要任务专用逻辑 | 在 `src/AcControlLawManager.c` 的 `AcControlLawTaskExtension` 实现 |
| 需要任务级控制通道仲裁、降级或回退 | 在 `src/AcControlMode.c` 的 `AcControlModeTaskExtension` 实现 |
| 需要定制执行机构分配或硬件协调 | 在 `src/AcActuatorAllocate.c` 的 `AcActuatorAllocateTaskExtension` 实现 |
| 需要新增模式条件、模式动作或制导组合 | 分别在 `AcMissionMode.c`、`AcWorkMode.c`、`AcGuidance.c` 的对应 `*TaskExtension` 实现 |

原则：`algorithm_ids` 只控制算法闭包和绑定表，不会自动建立运行时分派。

## 3. 标准执行步骤

### 第一步：确认任务接口

明确输入、输出、单位、坐标系、采样周期、有效性和限制条件：

- 输入来自导航、制导、传感器还是任务状态；
- 输出是体轴力矩、磁矩、轮力矩、推力脉冲或控制计划；
- 使用哪个坐标系和符号约定；
- 需要哪些有效性标志；
- 何时回退到安全模式或禁用控制器。

### 第二步：修改 JSON

先修改配置，再运行生成器。

| 修改内容 | 文件 |
| --- | --- |
| 模式、迁移、条件、阈值 | `config/work_mode_table.json` |
| 定姿、制导、控制计划、算法闭包 | `config/algorithm_call_table.json` |
| 参数、增益、限制 | `config/algorithm_parameters.json` |

### 第三步：运行生成器

```sh
python3 tools/generate_mode_tables.py \
  --work-mode-table config/work_mode_table.json \
  --algorithm-call-table config/algorithm_call_table.json \
  --algorithm-parameters config/algorithm_parameters.json \
  --corelib-root ../GNC_Corelib \
  --out-root .
```

生成器把 JSON 展开为模式表、参数表、枚举、绑定关系和算法 selection。它是配置到
运行时代码的第一阶段。

### 第四步：运行物化器

```sh
python3 tools/materialize_corelib.py \
  --corelib-root ../GNC_Corelib \
  --selection config/task_algorithm_selection.generated.json \
  --output TaskAlgorithms \
  --prune
```

物化器根据 selection 复制当前需要的 canonical Corelib 算法源码和头文件。
`TaskAlgorithms/` 是派生目录，禁止手工修改。

### 第五步：实现自定义控制逻辑

优先在现有扩展点中实现：

| 文件 | 扩展函数 | 主要用途 |
| --- | --- | --- |
| `src/AcControlLawManager.c` | `AcControlLawTaskExtension` | Corelib 之外的定制控制律、增益调度和控制混合 |
| `src/AcControlMode.c` | `AcControlModeTaskExtension` | 控制通道仲裁、降级和任务回退 |
| `src/AcActuatorAllocate.c` | `AcActuatorAllocateTaskExtension` | 定制执行机构分配和硬件协调 |
| `src/AcGuidance.c` | `AcGuidanceTaskExtension` | 任务专用制导组合和参考仲裁 |
| `src/AcWorkMode.c` | `AcWorkModeTaskExtension` | 任务时序和模式动作 |
| `src/AcMissionMode.c` | `AcMissionModeTaskExtension` | 任务条件、约束和故障策略 |

扩展函数默认空实现。只有有明确任务需求时才填入逻辑，并保持输入输出有限性、单位
和有效性语义。

### 第六步：构建和验证

```sh
python3 tools/build_42_template.py --42-root ../42 --headless \
  --jobs 4 --force-rebuild
python3 -m unittest discover -s tests -v
python3 tools/run_reference_case.py --duration 120
```

构建通过后，检查：

- 模式迁移是否符合预期；
- FSW fault 状态是否符合预期；
- 测量有效掩码是否正确；
- 控制输出是否满足力矩、磁矩、轮速和推力限制；
- 真值文件只用于对照，不作为传感器输入；
- 性能评价使用有效测量和真值对照。

## 4. Corelib 控制算法读取方式

Corelib 没有逐算法独立 Markdown 手册，接口定义在各算法头文件中。完成第 1 节的
Corelib 导航阅读后，实际适配某个控制算法时读取：

1. `../GNC_Corelib/include/gnc/**/<algorithm>.h`
2. 需要边界语义时读取对应 `tests/**/<test>.c`
3. 需要公式、阈值或状态顺序时读取对应 `src/**/<algorithm>.c`

不要默认读取整个 Corelib、整个 `TaskAlgorithms/` 或全部测试。

## 5. generate 前后规则

| Agent 修改 | 顺序 |
| --- | --- |
| 模式、迁移、条件、参数、算法闭包 | 在 generate 之前修改 JSON |
| 新生成语义 | 先修改生成器，再修改 JSON，最后运行 generate |
| Corelib 算法的运行时分派和 typed I/O 适配 | 在 generate/materialize 之后修改 `src/` |
| `*TaskExtension` 自定义控制逻辑 | 在 generate/materialize 之后修改 |
| Corelib 之外的新算法模块 | 放入 `src/` 或 `task/`，在 build 之前实现 |

标准顺序：

```text
修改 JSON
 -> generate
 -> materialize
 -> 实现手写控制逻辑或扩展点
 -> build
 -> unit test
 -> 42 reference run
```

## 6. 禁止修改

- `*.generated.*`
- `TaskAlgorithms/**`
- `build/**` 中的构建产物
- `config/task_algorithm_selection.generated.json`
- Corelib 发布目录 `../GNC_Corelib`

需要改变派生内容时，修改配置、生成器或手写源文件，然后重新生成、物化、构建和
验证。

## 7. 完成检查

- 任务需求已映射到配置、Corelib 算法或明确的 `*TaskExtension`；
- JSON 改动在 generate 之前完成；
- Corelib 算法选择已重新生成并物化；
- 自定义控制逻辑已接入正确阶段；
- 单位、坐标系、符号、有效性和限幅正确；
- 构建、单元测试和参考运行通过；
- 性能结论使用有效测量和真值对照。

## P0 platform and evidence contract

Use `AcPlatformEphemeris` for GPS/model selection and `AcFswMath` for passive
scalar-last q_bn, C_bn and N-to-B vector transforms. Never correct a sign by
trial flips in task code: reproduce it with the production C direction test.
`tests/test_platform_contract.py` compiles the real bridge and math sources.
GPS invalidity propagates as invalid data; no truth fallback in GPS mode.

Simulation builds default to TRACE=1; file output is enabled only by
GNC_TRACE_EVENTS. For flight/timing measurements build with TRACE=0. The bounded
trace records actual calls and accepted consumers; task extensions add hooks at
actual execution sites. Do not fabricate final contribution from mode selection.
Corelib reference parameters are simulation starting points; task parameters,
limits and timing remain explicit. Approval metrics/windows are not tunables.
