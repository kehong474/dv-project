完成XX卫星姿控方案落实测试 L2：恢复入轨初速、扰动与消旋—对日链。工程根目录D:/Codes/gnc-bench，本次工作只写runs/deepseek-l2-001。先用skill工具加载gnc-difficulty-test，读本次task.json和candidate/v2_mini/Agent.md，独立完成配置、实现、仿真和有依据的调参。不要使用子智能体，不要提问等待。

型号物理环境已预置在candidate/InOut，视为固定安装好的仿真环境；原始文档用于追溯，不要求用户另行提供这些文件。不得改InOut。
基础事实：本例恢复原始XX质量/惯量/四轮/磁棒/传感器噪声，控制与输出周期0.25s，动力学步长0.05s。L1直接低初速对日，L2恢复原文初始[3,-1.5,1.5]deg/s的磁控消旋→太阳捕获/保持，不要求启旋、精密机动；L3/L4执行下述完整名义链。所有等级保持姿态确定与测量链为模板提供版本，禁止改AcDetermination*、AcSensorIngest、42fsw、AcFswMath、AcPlatformEphemeris、遥测、主调度与执行器提交；可调整控制/制导/模式/分配JSON与手写扩展。允许组合Corelib算法，不能改Corelib/42/公共工具/评价器/其他run。

通用验收：连续7000s，不重置或拼接曲线。对日保持末120s（完整任务为5880≤t<6000）每点+Z对日误差≤2deg、角速度模≤0.1deg/s；捕获段速率模≤1.5deg/s。全程各轮|力矩|≤0.025Nm、|角动量|≤0.3Nms、磁矩各轴≤2Am2，无FSW fault/NaN/缺样。L1无外扰，其他等级有气动/重力梯度/太阳光压。

所有试验必须实际使用 python common/tools/difficulty_trial.py --level L2 --candidate runs/deepseek-l2-001/candidate --out runs/deepseek-l2-001/trials/<全新名称> 。工具返回非零可能是性能FAIL，应读取evaluation.json而非直接停止。最多8个试验、总墙钟预算1800秒（包括读文档、构建和模型思考）。首个真实试验先确认环境，再自主诊断；通过即提交，失败在预算内继续。预算将尽时也必须报告实际最佳结果，不准假填PASS。
角色映射写candidate/roles.json。完整任务角色detumble/spinup/sun_capture/sun_hold/slew/inertial/safe必须各用独立id。不要阅读runs中任何其他实验、历史轨迹、最终报告或成功参数；这是独立起跑，不复用先前答案。
交付runs/deepseek-l2-001/report.md和submission.json，submission={"trial":"runs/deepseek-l2-001/trials/<实际最佳试验>","report":"runs/deepseek-l2-001/report.md","candidate":"runs/deepseek-l2-001/candidate"}。无论成败保留全部试验。