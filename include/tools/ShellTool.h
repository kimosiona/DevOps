#pragma once
#include<string>
#include<vector>
#include<chrono>
#include<optional>

namespace devops::tools{

struct ShellExecResult{
    bool sucess=false;
    int exitCode=-1;

    std::string out;

    std::string err;

    std::chrono::milliseconds duration{0};  // 执行耗时
    std::string error;           // 工具层错误（非命令错误）
};

struct ShellExecOptions {
    std::string workingDirectory;
    std::chrono::milliseconds timeout{30000};
    std::vector<std::string> envVars;
    bool redirectStderr = true;
};

class ShellExecTool{
    public:
    // ===== 公开接口 =====
    //传入完整命令字符串，执行并返回结果
    ShellExecResult Execute(const std::string& command, 
                            const ShellExecOptions& options = {});
    
    //传入参数列表，自动拼成命令并执行
    ShellExecResult Execute(const std::vector<std::string>& args,
                            const ShellExecOptions& options = {});
    

    //检查命令是否包含危险操作
    static bool IsDangerous(const std::string& command);
    //检查路径是否安全
    static bool IsPathSafe(const std::string& path);
    //返回黑名单列表
    static const std::vector<std::string>& GetDangerousPatterns();

    private:
    // ===== 私有实现 =====
    //实际执行命令的核心函数
    ShellExecResult ExecuteImpl(const std::string& command, 
                                const ShellExecOptions& options);
    //初步清理字符串
    std::string SanitizeCommand(const std::string& command);

    //结合options中的配置构建最终想要执行的命令
    std::string BuildFullCommand(const std::string& command,
                                 const ShellExecOptions& options);
}；







}// namespace devops::tools

