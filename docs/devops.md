# DevOps Plan

## 目标

本项目的 DevOps 部分用于证明项目具备自动化构建、测试、代码质量检查和
部署能力。现阶段先建立流程骨架，后续随着功能实现逐步补充真实命令。

## Jenkins

Jenkins 负责自动化构建与测试。

建议流水线阶段：

1. Checkout：拉取代码。
2. Configure：执行 CMake 配置。
3. Build：编译 C++ 项目。
4. Test：运行单元测试和集成测试。
5. Quality：触发 SonarQube 静态分析。
6. Archive：归档构建产物和测试报告。

## Ansible

Ansible 负责自动化部署。

初期部署目标可以是本机或一台 Linux 虚拟机：

- 创建应用目录。
- 上传可执行文件和配置样例。
- 设置运行用户和权限。
- 启动或更新应用进程。

## SonarQube

SonarQube 用于代码静态分析。

关注点：

- 潜在 bug。
- 代码异味。
- 复杂度。
- 重复代码。
- 安全风险。

## 当前阶段验收

- 仓库中存在 `deploy/Jenkinsfile`。
- 仓库中存在 `deploy/ansible/`。
- 本地有统一的 build/test/lint/run 脚本入口。
- 文档说明 Jenkins、Ansible、SonarQube 的职责。
