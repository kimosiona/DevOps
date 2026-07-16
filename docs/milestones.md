# Milestones

## M1: 项目环境搭建 

- 明确需求、设计、接口和 DevOps 文档。
- 整理 C++/CMake 项目结构。
- 提供 build、test、lint、run 脚本入口。
- 准备 Jenkins、Ansible、SonarQube 接入骨架。

## M2: TUI界面

- 支持终端输入任务。
- 展示任务状态、工具输出和最终结果。
- 支持退出、清屏、查看历史等基础命令。

## M3: Agent以及上下文

- 保存多轮对话上下文。
- 维护当前任务状态。
- 将上下文持久化到 JSON 文件。

## M4: 本地工具

- [x] 文件读取。
- [x] 文件写入。
- [x] 文件编辑。
- [x] Shell 命令执行。
- [x] 危险操作提示和确认。

## M5: Skill

- [x] 从配置文件加载 skill。
- [x] 注册 skill 名称、描述、参数和执行器。
- [x] 记录 skill 调用结果。
- [x] 实现并注册 Web Search Skill executor。

## M6:Mcp与Web接入

- [x] 支持真实 HTTP 请求。
- [x] 支持 Mock Web 搜索结果整理和来源展示。
- [x] 接入 MCP 服务并调用工具。

## M7: Logs与Replay

- [x] 记录每次任务的输入、状态变化、结果和错误。
- [x] 记录结构化的工具名称、参数和执行时长。
- [x] 支持按历史记录查看任务结果和执行步骤。
- [x] 支持重新执行历史任务。

## M8: CI/CD与测试

- Jenkins 自动构建与测试。
- SonarQube 静态分析。
- Ansible 自动部署。

## M9: TUI Dashboard 与 CI 诊断

- [x] 以共享 ViewModel 渲染任务、工具时间线、Diff、权限和 CI 诊断摘要。
- [x] 对本地 Job 日志给出确定性的根因、证据、可重试判断和建议操作。
- [x] 在显式确认后从 GitLab API 采集 Job/Pipeline 元数据与 Trace，再复用同一诊断引擎。
- [x] 覆盖 GitLab YAML、Artifact/Cache、磁盘空间与平台工具链等常见失败。
- [x] 自动发现项目或分支最近一个非允许失败的 Job。
- [x] 从证据生成可执行的本地复现计划，并在用户确认后运行验证。
- [x] 对唯一且高度可信的 CMake 目标名拼写错误展示并应用单行修复 Diff。
- [x] 对 GitLab 读取和本地修复使用两阶段权限确认，不自动提交或推送。

## M10: CI Rescue 扩展

- [ ] 增加更多窄而可靠的修复 recipe，每条规则都有独立测试和失败保护。
- [ ] 保存救援证据、计划、Diff 与验证结果，支持历史查看和回放。
- [ ] 在真实 GitLab 项目中完成分支失败到本地修复的验收演示。
