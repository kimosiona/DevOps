# Milestones

## M1: Project Foundation

- 明确需求、设计、接口和 DevOps 文档。
- 整理 C++/CMake 项目结构。
- 提供 build、test、lint、run 脚本入口。
- 准备 Jenkins、Ansible、SonarQube 接入骨架。

## M2: Basic TUI

- 支持终端输入任务。
- 展示任务状态、工具输出和最终结果。
- 支持退出、清屏、查看历史等基础命令。

## M3: Agent State and Context

- 保存多轮对话上下文。
- 维护当前任务状态。
- 将上下文持久化到 JSON 文件。

## M4: Local Tools

- 文件读取。
- 文件写入。
- 文件编辑。
- Shell 命令执行。
- 危险操作提示和确认。

## M5: Skill System

- 从配置文件加载 skill。
- 注册 skill 名称、描述、参数和执行器。
- 记录 skill 调用结果。

## M6: Web and MCP Integration

- 支持 HTTP 请求。
- 支持 Web 搜索结果整理。
- 接入 MCP 服务并调用工具。

## M7: Logs and Replay

- 记录每次任务的输入、状态变化、工具调用和输出。
- 支持按历史记录回放执行过程。

## M8: CI/CD and Quality

- Jenkins 自动构建与测试。
- SonarQube 静态分析。
- Ansible 自动部署。
