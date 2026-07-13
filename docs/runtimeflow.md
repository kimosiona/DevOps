# Runtime Flow

## Step 1

- input :  
  ```read README.md```
- expected output :  
  
```bash
  [task-2] status = waiting, input = "read README.md"
  -> Planning...
  耗时时间： 13ms
  --- Output ---
  FileReadTool read: README.md

  AI Coding Agent

  本项目是武汉大学暑期 DevOps 实践项目，选题为“AI 编程智能体”。

  目标是开发一个 C++ TUI 终端应用，支持多轮对话、上下文管理、本地工具调用、
  执行过程展示、日志记录与历史回放，并结合 Jenkins、Ansible 和 SonarQube
  完成自动化构建、部署和代码质量检查。

  ### Requirements

  - CMake >= 3.16
  - C++17 compiler
  - Windows: MSVC 2022
  - macOS: Apple Clang
  - Linux: GCC

  ### Build

  cmake -S . -B build
  cmake --build build
  ./build/devops_app

  ### Documents

  - `docs/requirements.md`: 需求说明。
  - `docs/design.md`: 架构设计。
  - `docs/api.md`: 内部接口草案。
  - `docs/devops.md`: DevOps 流程规划。
  - `docs/milestones.md`: 开发里程碑。
  - `docs/git-workflow.md`: Git 协作流程。

  --- End ---
  ```

- 启动并介绍该智能体
  
## Step 2

- input :  
  ```write demo.txt hello```
- expected output :  
  
  ```bash
  [task-4] status = waiting, input = "write demo.txt hello"
  -> Planning...
  耗时时间： 8ms
  --- Output ---
  FileWriteTool wrote: demo.txt
  --- End ---
- 将"hello"写入文件demo.txt
  
## Step 3

- input :  
  ```read demo.txt```
- expected output :  
  
  ```bash
  [task-5] status = waiting, input = "read demo.txt"
  -> Planning...
  耗时时间： 6ms
  --- Output ---
  FileReadTool read: demo.txt

  hello
  --- End ---  
- 读取文件demo.txt中的"hello"
  
## Step 4

- input :  
  ```write demo.txt hello world```
- expected output :  
  
  ```bash
  [task-6] status = waiting, input = "write demo.txt hello world"
  -> Planning...

  === Permission Required ===
  Action:     file_write
  Target:     demo.txt
  Risk Level: high
  Reason:     File already exists and will be   overwritten.
  Allow this operation? [y/N]:
- 将overwrite写入demo.txt并询问是否覆盖原内容
  
## Step 5

- input :  
  ```n```
- expected output :  
  
  ```bash
  Error: Permission denied by user.
- 不覆盖原内容
  
## Step 6

- input :
  
  ```edit demo.txt hello => nihao```

- expected output :

  ```bash
  [task-24] status = waiting, input = "edit demo.txt hello => nihao"
  -> Planning...

  === Permission Required ===
  Action:     file_edit
  Target:     demo.txt
  Risk Level: high
  Reason:     Editing changes an existing file.
  Allow this operation? [y/N]:
  ```

- 更改文件内容并询问是否允许

## Step 7

- input :

  ```y```

- expected output :

  ```bash
  耗时时间： 6ms
  --- Output ---
  FileEditTool updated: demo.txt
  --- End ---
  ```

- 允许更改

## Step 8

- input :  
  
  ```shell pwd```
- expected output :  
  
  ```bash

  [task-7] status = waiting, input = "shell pwd"
  -> Planning...
  耗时时间： 53ms
  --- Output ---  

  项目地址  

  --- End ---
- 打印当前工作目录
  
## Step 9

- input :  
  
  ```shell rm -rf demo.txt```
- expected output :  
  
  ```bash
  [task-8] status = waiting, input = "shell rm -rf demo.txt"
  -> Planning...

  === Permission Required ===
  Action:     shell_exec
  Target:     rm -rf demo.txt
  Risk Level: high
  Reason:     Shell command matches permissions.json dangerous command rules.
  Allow this operation? [y/N]:
- 删除名为demo.txt的文件并询问是否允许

## Step 10

- input :  
  
  ```y```
- expected output :  

   ```bash
  耗时时间： 52ms
  --- Output ---
  Shell command finished with no output.
  --- End ---
- 允许删除

## Step 11

- input :  

  ```help```

- expected output :  

  ```bash
  Commands:
  help              Show this help
  read <path>       Read a file
  write <path> <text>  Write text to a file
  edit <path> <old> => <new>  Replace text in a file
  shell <command>   Execute a shell command
  history           Show task history
  history <task-id> Show one task
  history clear     Clear task history
  context           Show saved conversation context
  context clear     Clear saved conversation context
  skill <name>      Execute a registered skill
  replay <task-id>  View recorded task
  rerun <task-id>   Execute task again
  mcp tools         List available MCP tools
  mcp call <tool> [args] Call an MCP tool
  exit / quit      Quit application

  Examples:
  read src/tools/ShellTool.cpp
  shell ls -la
  skill build_project
  history
  replay task-1
  rerun task-1
  mcp tools
  mcp call demo.echo hello
  mcp call filesystem.list_allowed_directories
  ```

- 帮助列表

## Step 12

- input :
  
  ```rerun task-4```

- expected output :
  
  ```bash  

  [task-9] status = waiting, input = "rerun task-4"  
  -> Planning...
  耗时时间： 9ms
  --- Output ---
  === Re-run task-4 ===
  Original input: write demo.txt hello

  FileWriteTool wrote: demo.txt
  --- End ---
  ```

- 重新运行task-4

## Step 13

- input :
  
  ```history clear```

- expected output :

  ```bash
  [task-18] status = waiting, input = "history clear"
  -> Planning...
  耗时时间： 5ms
  --- Output ---
  History cleared.
  --- End ---
  ```

- 清空历史记录

## Step 14

- input :

  ```mcp tools```

- expected output :

  ```bash
  [task-19] status = waiting, input = "mcp tools"
  -> Planning...
  耗时时间： 7ms
  --- Output ---
  === MCP Tools (16) ===
  demo.echo - Return the provided text for MCP connectivity checks.
  Usage: mcp call demo.echo <text>
  demo.project_info - Show basic information about this AI Coding Agent project.
  Usage: mcp call demo.project_info
  filesystem.read_text_file - Read a text file within allowed directories.
  Usage: mcp call filesystem.read_text_file path=README.md
  ...
  filesystem.list_allowed_directories - List allowed filesystem roots.
  Usage: mcp call filesystem.list_allowed_directories
  ```

- 调出可用的mcp tool并说明其用法

## Step 15

- input :

  ```mcp call demo.echo hello```

- expected output :

  ```bash
  [task-20] status = waiting, input = "mcp call demo.echo hello"
  -> Planning...
  耗时时间： 8ms
  --- Output ---
  === MCP Call: demo.echo ===
  [demo] MCP echo: hello
  --- End ---
  ```

- 返回其输入的内容text，如"hello"

## Step 16

- input :

  ```mcp call demo.project_info```

- expected output :

  ```bash
  [task-21] status = waiting, input = "mcp call demo.project_info"
  -> Planning...
  耗时时间： 8ms
  --- Output ---
  Project: AI Coding Agent
  Language: C++17
  Interface: terminal TUI
  Build system: CMake
  MCP tools: echo, project_info
    -- End ---
  ```

- 获取项目结构，配置和元数据

## Step 17

- input :
  
  ```skill build_project```

- expected output :

  ```bash
  [task-26] status = waiting, input = "skill build_project"
  -> Planning...
  耗时时间： 1477ms
  --- Output ---
  -- Selecting Windows SDK version 10.0.26100.0 to target Windows 10.0.26200.
  -- Configuring done (0.2s)
  -- Generating done (0.2s)
  -- Build files have been written to: 项目地址/build
  适用于 .NET Framework MSBuild 版本 17.14.23+b0019275e

  devops_core.vcxproj -> 项目地址\build\Debug\devops_core.lib
  devops_app.vcxproj -> 项目地址\build\Debug\devops_app.exe
  devops_tests.vcxproj -> 项目地址\build\Debug\devops_tests.exe

  --- End ---
  ```

- 使ai智能体加载名为build_project的技能

## Step 18

- input :

  ```context clear```

- expected output :

  ```bash
  [task-22] status = waiting, input = "context clear"
  -> Planning...
  耗时时间： 4ms
  --- Output ---
  Context cleared.
  --- End ---
  ```

- 清除对话

## Step 19

- input :  
  
  ```exit```

- expected output :  
  
  ``` bash
  Bye.
- 退出并结束
