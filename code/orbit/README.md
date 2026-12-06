# Orbit 五区联动分析（2–1–2）

入口为 `code/orbit/index.html`。在项目根目录启动本地服务（同时托管静态页面与可选大模型转发代理）：

```bash
python3 code/orbit/server.py --port 8766 --bind 127.0.0.1
```

访问 <http://127.0.0.1:8766/code/orbit/index.html>。仅离线浏览（不调用外部大模型）也可运行 `python3 -m http.server 8766 --bind 127.0.0.1`。运行时使用本地 D3 7.9 和分运行真实证据包，默认不需要联网。

桌面固定为 **2–1–2 五区布局**：左上时间图、左下问题分析（`事件分布` / `信息总结` / `提示草稿` 三页签）、中间卫星轨迹图（含 `观测视角 / 回溯视角` 与 `约 2×` 鱼眼局部展开）、右上证据图、右下状态图。默认运行 L3。

## 核心交互与功能

- **时间图**：下方拖动刷选，按与时间范围相交的完整步骤统计 token；卫星轨迹位置不随筛选改变。
- **问题分析（原桑吉图区域三页签）**：
  - `事件分布`：默认展示 2 列精简桑吉（`工具行动 → 问题类型`），保留评测失败项与 Token 分布切换。流宽仅表示失败调用次数，不把分布画成根因。
  - `信息总结`：分为 `01 观察到的事实`、`02 候选解释`、`03 与验收问题的关系` 三层，附带可点击步骤/seq 引用；配置大模型后可一键生成带引用的模型草稿。
  - `提示草稿`：支持从当前运行的真实修复 Diff 调用大模型提炼高层规则或手动起草，提供行内编辑、`确认保存（人工已审核）` 与复制；内置 `规则库与相似任务` 子视图，支持跨运行相似任务自动匹配、导出 `System Prompt` / `AGENTS.md` / `JSON` 规则包，以及新任务执行前预检（Pre-flight Check）。
- **卫星轨迹图与错误步骤溯源**：
  - **`观测视角`**（默认）：严格按收到评测反馈的时刻偏移（`feedbackOffset`），无未来泄露。
  - **`回溯视角`**：叠加基于真实修复 Diff 反向匹配（`traceFailureOrigins`）计算出的**候选引入步（琥珀环）**、**潜在偏离虚线带**、**引入 ⇢ 失败虚线弧**与**修复 → 验证青色弧**，自动剥离纯诊断打印清理改动，并明确区分「Agent 引入」与「初始模板遗留」（如 L1/L2 的 `AcGuidance.c`）。
  - **`鱼眼查看`**：在轨道面板下部展开 `约 2×` 交互式局部放大视图与 `当前焦点` 卡片，点选局部卫星同步联动全页；点 `复位` 关闭局部视图并保留焦点。
- **证据图**：展示行动、反馈与来源的 3 节点关联图，或在回溯/评测焦点下展示 4 节点溯源链（`候选引入 ⇢ 首次失败 ⇢ 有效修复 ⇢ 验证改善`）；提供简短自然语言整理与原文快捷展开入口。
- **状态图**：严格按所选对象结束时刻显示阶段推进、最近评测、问题跟踪与验收状态矩阵（不提前泄露后续 PASS）。点击矩阵中任意**红色失败 Gate** 可自动切入 `回溯视角` 并精准高亮该 Gate 对应的引入步与修复步。
- **保留状态与对比**：右上 `＋保留` 保存对象、时刻、筛选条件与备注，存于浏览器 `localStorage`，支持跨运行同类对象双栏对比。

## 大模型接口配置（OpenAI 兼容，零 Mock）

未配置大模型前不填入编造的模型回复；配置后仅在显式点击按钮时发送当前真实证据包，真实返回结果自动持久化至 `code/orbit/llm_cache.json`。

- 方式 1：点击页面右上角 **`配置模型接口`**，填入 `Base URL`、`API Key`、`Model`，点击 `测试连接` 与 `保存配置`（写入本地 `code/orbit/llm_config.json`，已 gitignore）。
- 方式 2：复制 `code/orbit/llm_config.example.json` 为 `code/orbit/llm_config.json` 并填写字段。
- 方式 3：设置环境变量 `ORBIT_LLM_BASE_URL`、`ORBIT_LLM_API_KEY`、`ORBIT_LLM_MODEL`，可使用命令行批跑：
  ```bash
  python3 code/orbit/llm_assist.py --test
  python3 code/orbit/llm_assist.py --batch all
  ```

## 构建与验证

```bash
python3 code/orbit/build.py
python3 code/orbit/build.py --check
node code/orbit/verify.cjs
python3 explorer/verify.py
```

- 普通构建只用 Python 标准库和 `explorer/pipeline/` 公共解析器，从 `data/DSH数据_GNC运行/` 原始日志重建 `evidence/`，并校验 `llm_cache.json` 中的步骤引用。
- `verify.cjs` 覆盖 2,075 项数据检查：498 个步骤、588 次调用、阶段覆盖、token 守恒、2 列与 3 列流量守恒、5 条运行确定性反向溯源（Baseline 20→27、L1/L2 模板遗留、L3 57/62→89 与 59/62→92 且剔除步 95 日志清理、L4 117/119→159/160 与构建报错源头 119→133）、以及状态图无未来泄露。
- 如需重算语义聚类，单独运行 `semantic_build.py`（需将 Hugging Face 的 `intfloat/multilingual-e5-small` 放至 `code/orbit/model/`）；日常运行、普通构建与验证均不需要模型权重。
