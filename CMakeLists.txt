cmake_minimum_required(VERSION 3.16)

project(DevOps)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_executable(devops_app
    src/main.cpp
    src/agent/Agent.cpp
    src/context/ContextManager.cpp
    src/permission/PermissionManager.cpp
    src/permission/RiskLevel.cpp
    src/tui/TuiApp.cpp
    src/tools/FileReadTool.cpp
    src/tools/FileWriteTool.cpp
    src/tools/ShellTool.cpp
    src/tools/ToolDispatcher.cpp
    src/logging/Logger.cpp
    src/logging/ExecutionLog.cpp
    src/storage/HistoryStorage.cpp
    src/logging/Logger.cpp
    src/logging/ExecutionLog.cpp
    src/storage/HistoryStorage.cpp
    src/logging/Logger.cpp
    src/logging/ExecutionLog.cpp
)

target_include_directories(devops_app
    PRIVATE
        include
)
