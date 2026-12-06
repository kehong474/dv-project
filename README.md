# ORBIT · Agent 执行过程、错误溯源与高层规则复用（DV Project）

面向 GNC Agent 执行轨迹（`Baseline`、`L1`–`L4`，共 498 步、588 次工具调用）的本地可视化分析系统，包含主界面 **ORBIT 五区联动分析（2–1–2）** 与配套数据工具 **DSH 修复回合解释器（Explorer）**。所有展示与溯源均直接基于本地真实原生日志（`data/DSH数据_GNC运行`），零 Mock 数据，零前端第三方依赖（D3 7.9 本地离线加载）。

## 快速启动与复现

### 环境要求
- Python 3.9+（仅使用标准库，无需 `pip install`）
- Node.js 18+（用于运行数据验收脚本 `verify.cjs`）

### 1. 启动本地服务（支持静态展示 + 可选大模型转发）

在项目根目录运行：

```bash
python3 code/orbit/server.py --port 8766 --bind 127.0.0.1
```

在浏览器打开：
- **ORBIT 主界面**：http://127.0.0.1:8766/code/orbit/index.html
- **DSH 修复回合解释器**：http://127.0.0.1:8766/explorer/index.html

> 仅需纯静态离线浏览时，也可运行 `python3 -m http.server 8766 --bind 127.0.0.1`。

### 2. 配置大模型接口（可选，OpenAI 兼容）

支持任意 OpenAI 兼容 `/v1/chat/completions` 接口（DeepSeek / OpenAI / 第三方中转 / 本地 Ollama），任选一种方式配置：

1. **页面内配置（推荐）**：点击页面右上角 **`配置模型接口`** → 填入 `Base URL`、`API Key`、`Model` → 点 **`测试连接`** → **`保存配置`**（保存在本地 `code/orbit/llm_config.json`，已加入 `.gitignore`，不会上传）。
2. **配置文件**：复制 `code/orbit/llm_config.example.json` 为 `code/orbit/llm_config.json` 并填入参数。
3. **环境变量 / 批量预生成**：
   ```bash
   export ORBIT_LLM_BASE_URL="https://api.deepseek.com/v1"
   export ORBIT_LLM_API_KEY="sk-..."
   export ORBIT_LLM_MODEL="deepseek-chat"
   python3 code/orbit/llm_assist.py --test
   python3 code/orbit/llm_assist.py --batch all
   ```

所有真实大模型返回结果均会带引用校验并持久化缓存在 `code/orbit/llm_cache.json`。

### 3. 从原始数据重建与全量验收

```bash
# 从 data/DSH数据_GNC运行 重建 ORBIT 离线证据包并校验
python3 code/orbit/build.py
python3 code/orbit/build.py --check

# 运行 ORBIT 数据模型与错误溯源断言（2,075 项检查）
node code/orbit/verify.cjs

# 运行 Explorer 原始记录一致性校验（3,900 项检查）
python3 explorer/verify.py
```

## 核心功能

1. **2–1–2 五区联动分析**：左上时间图与时间刷选、左下问题分析三页签（`事件分布` 2 列精简桑吉 / `信息总结` 三段式结构 / `提示草稿`）、中栏卫星轨迹图 + `约 2×` 鱼眼局部展开、右上证据图与原文入口、右下所选时刻状态图与验收状态矩阵。
2. **观测视角 / 回溯视角双模式错误溯源**：
   - **观测视角**：严格按评测反馈到达时刻偏移，无未来泄露。
   - **回溯视角**：基于修复回合真实 `diff`（`old_string` 精确匹配 / JSON 键比对）反向定位**候选引入步**，自动剥离纯诊断打印清理改动（如 L3 步骤 95），区分 **Agent 引入**（`Baseline` 步 20、`L3` 步 57/59/62、`L4` 步 117/119）与 **初始模板遗留**（`L1`、`L2`），支持点击右下验收矩阵中任意红色失败 Gate 精准高亮其 `引入 ⇢ 失败 ⇢ 修复 → 验证` 完整链路。
3. **大模型辅助总结、高层规则提炼与相似任务复用**：
   - 在 `信息总结` 一键调用大模型整理当前步骤/评测，在 `提示草稿` 从真实修复链提炼高层规则并人工编辑/审核；
   - 在 `规则库与相似任务` 自动跨运行匹配相似任务（如 L1 与 L2 的 `sun_hold_rate` 同构问题），支持一键导出 `System Prompt` / `AGENTS.md` / `JSON` 规则包，并对新相似任务执行行动前预检（Pre-flight Check）。

## 目录结构

```text
├── README.md                        # 项目总览与复现说明
├── code/orbit/                      # ORBIT 主系统
│   ├── index.html / styles.css      # 2–1–2 深色分析界面
│   ├── model.js                     # 纯数据适配与确定性反向溯源引擎
│   ├── app.js                       # 五区联动、鱼眼展开、规则审核与相似任务应用
│   ├── server.py                    # 本地静态托管 + OpenAI 兼容 LLM 代理服务
│   ├── llm_assist.py                # 真实证据打包、LLM 调用与 CLI 批处理
│   ├── llm_config.example.json      # 大模型接口配置模板（私有配置请用 llm_config.json）
│   ├── llm_cache.json               # 真实大模型输出缓存
│   ├── build.py / verify.cjs        # 离线证据包构建与 2,075 项自动化校验
│   ├── data.js / annotations.json   # 语义聚类结果与人工核查标注
│   └── evidence/                    # 5 条运行的离线证据包
├── explorer/                        # DSH 修复回合解释器及共用解析管线（pipeline/、vendor/d3）
├── analysis/                        # 轨迹探索脚本与统计输出
├── data/DSH数据_GNC运行/            # 5 条 GNC Agent 原始运行归档（重建与校验数据源）
└── doc/orbit-ui-212/                # 新版 2–1–2 UI 设计规格文档
```
