cmake_minimum_required(VERSION 3.16)

project(DevOpsAgent VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(CURL REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

if(MSVC)
    add_compile_options(/utf-8)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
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
    src/runtime/RuntimePaths.cpp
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

target_compile_definitions(devops_core PUBLIC DEVOPS_AGENT_VERSION="${PROJECT_VERSION}")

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

include(GNUInstallDirs)

install(TARGETS devops_app RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY config/ DESTINATION config)
install(FILES README.md DESTINATION .)
install(DIRECTORY docs/ DESTINATION docs FILES_MATCHING PATTERN "*.md")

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

set(CPACK_PACKAGE_NAME "ai-coding-agent")
set(CPACK_PACKAGE_VENDOR "Wuhan University DevOps Practice Team")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Portable C++ terminal AI coding agent")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
if(APPLE)
    set(CPACK_GENERATOR "TGZ;ZIP")
    if(CMAKE_OSX_ARCHITECTURES MATCHES "arm64.*x86_64|x86_64.*arm64")
        set(CPACK_SYSTEM_NAME "macOS-universal2")
    else()
        set(CPACK_SYSTEM_NAME "macOS-${CMAKE_SYSTEM_PROCESSOR}")
    endif()
elseif(WIN32)
    set(CPACK_GENERATOR "ZIP")
    set(CPACK_SYSTEM_NAME "Windows-${CMAKE_SYSTEM_PROCESSOR}")
else()
    set(CPACK_GENERATOR "TGZ")
    set(CPACK_SYSTEM_NAME "Linux-${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(CPACK_PACKAGE_FILE_NAME
    "${CPACK_PACKAGE_NAME}-${CPACK_PACKAGE_VERSION}-${CPACK_SYSTEM_NAME}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
