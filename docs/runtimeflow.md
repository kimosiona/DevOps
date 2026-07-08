# Runtime Flow

## Step 1

- input :  
  ```read README.md```
- expected output :  
  
  ```bash
  ╔═════════════════════════════════════════╗  
  ║         AI Coding Agent v0.2            ║  
  ╠═════════════════════════════════════════╣  
  ║      Tools: read | write | shell        ║  
  ║      Type 'help' for usage info.        ║  
  ╚═════════════════════════════════════════╝  

  本项目是武汉大学暑期 DevOps 实践项目，选题为“AI 编程智能体”。

  目标是开发一个 C++ TUI 终端应用，支持多轮对话、上下文管理、本地工具调用、
  执行过程展示、日志记录与历史回放，并结合 Jenkins、Ansible 和 SonarQube
  完成自动化构建、部署和代码质量检查。

  ## Requirements

  - CMake >= 3.16
  - C++17 compiler
  - Windows: MSVC 2022
  - macOS: Apple Clang
  - Linux: GCC
  
  ## Build
   

  cmake -S . -B build
  cmake --build build
  ./build/devops_app


  ## Documents

  - `docs/requirements.md`: 需求说明。
  - `docs/design.md`: 架构设计。
  - `docs/api.md`: 内部接口草案。
  - `docs/devops.md`: DevOps 流程规划。
  - `docs/milestones.md`: 开发里程碑。
  - `docs/git-workflow.md`: Git 协作流程。

  --- End ---
- 启动并介绍该智能体
  
## Step 2

- input :  
  ```write demo.txt hello```
- expected output :  
  
  ```bash
  [task-2] status = waiting, input = "write demo.txt hello"  
  -> Planning...  
  [task-2] status = done  
  --- Output ---  
  FileWriteTool wrote: demo.txt  
  --- End ---
- 将"hello"写入文件demo.txt
  
## Step 3

- input :  
  ```read demo.txt```
- expected output :  
  
  ```bash
  [task-3] status = waiting, input = "read demo.txt"  
  -> Planning...  
  [task-3] status = done  
  --- Output ---  
  FileReadTool read: demo.txt  

  hello  
  --- End ---  
- 读取文件demo.txt中的"hello"
  
## Step 4

- input :  
  ```write demo.txt overwrite```
- expected output :  
  
  ```bash
  [task-4] status = waiting, input = "write demo.txt overwrite"  
  -> Planning...  

  === Permission Required ===  
  Action:     file_write  
  Target:     demo.txt  
  Risk Level: high  
  Reason:     File already exists and will be overwritten.
  Allow this operation? [y/N]:
- 将overwrite写入demo.txt并询问是否覆盖原内容
  
## Step 5

- input :  
  ```n```
- expected output :  
  
  ```bash
  [task-4] status = failed  
  Error: Permission denied by user.
- 不覆盖原内容
  
## Step 6

- input :  
  
  ```shell pwd```
- expected output :  
  
  ```bash

  [task-5] status = waiting, input = "shell pwd"  
  -> Planning...  
  [task-5] status = done  
  --- Output ---  

  项目地址  

  --- End ---
- 打印当前工作目录
  
## Step 7

- input :  
  
  ```shell rm -rf temp```
- expected output :  
  
  ```bash
  [task-6] status = waiting, input = "shell rm -rf temp"  
  -> Planning...  

  === Permission Required ===  
  Action:     shell_exec  
  Target:     rm -rf temp  
  Risk Level: high  
  Reason:     Shell command matches a dangerous command pattern.  
  Allow this operation? [y/N]:
- 删除名为temp的文件并询问是否允许

## Step 8

- input :  
  
  ```n```
- expected output :  

   ```bash

   [task-6] status = failed  
   Error: Permission denied by user.
- 拒绝删除

## Step 9

- input :  
  
  ```exit```

- expected output :  
  
  ``` bash
  Bye.
- 退出并结束
  