cmake_minimum_required(VERSION 3.16)

project(DevOps)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(CURL REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

if(MSVC)
    add_compile_options(/utf-8)
endif()

add_library(devops_core
    src/agent/Agent.cpp
    src/context/ContextManager.cpp
    src/diagnostics/CiRescue.cpp
    src/diagnostics/GitLabCiEvidenceCollector.cpp
    src/diagnostics/RuleBasedCiDiagnosisEngine.cpp
    src/llm/LlmClient.cpp
    src/llm/DeepSeekClient.cpp
    src/permission/PermissionManager.cpp
    src/permission/RiskLevel.cpp
    src/mcp/McpJson.cpp
    src/mcp/McpArguments.cpp
    src/mcp/McpStdioTransport.cpp
    src/mcp/McpProtocol.cpp
    src/mcp/McpClient.cpp
    src/logging/Logger.cpp
    src/logging/ExecutionLog.cpp
    src/storage/HistoryStorage.cpp
    src/storage/ReplayService.cpp
    src/tools/FileEditTool.cpp
    src/tools/FileReadTool.cpp
    src/tools/FileWriteTool.cpp
    src/tools/ShellTool.cpp
    src/tools/ToolDispatcher.cpp
    src/skills/BuiltinSkills.cpp
    src/skills/SkillRegistry.cpp
    src/skills/WebSearchSkillExecutor.cpp
    src/tools/WebSearchTool.cpp
    src/tui/DiffRenderer.cpp
    src/tui/LineEditor.cpp
    src/tui/TerminalDashboard.cpp
    src/tui/TuiRenderer.cpp
    src/tools/HttpClient.cpp
    src/tools/MockWebSearchProvider.cpp
    src/tools/BailianWebSearchProvider.cpp
)

target_include_directories(devops_core PUBLIC include)

target_link_libraries(devops_core
    PRIVATE
        CURL::libcurl
        nlohmann_json::nlohmann_json
)

if(WIN32)
    target_link_libraries(devops_core PRIVATE user32)
endif()

add_executable(devops_app
    src/main.cpp
    src/tui/TuiApp.cpp
)

target_link_libraries(devops_app PRIVATE devops_core)

include(CTest)

if(BUILD_TESTING)
    add_executable(mcp_test_server tests/fixtures/McpTestServer.cpp)

    add_executable(devops_tests tests/CoreTests.cpp)
    target_link_libraries(devops_tests PRIVATE devops_core nlohmann_json::nlohmann_json)
    add_dependencies(devops_tests mcp_test_server)

    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-workdir")
    add_test(NAME devops_core_tests COMMAND devops_tests)
    set_tests_properties(devops_core_tests PROPERTIES
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/test-workdir"
        TIMEOUT 120
    )
endif()
