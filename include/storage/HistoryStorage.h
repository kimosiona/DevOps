#pragma once

#include <string>
#include <vector>

#include "agent/Task.h"

namespace devops::storage {

class Storage {
   public:
    Storage();

    // 保存任务到历史记录
    bool SaveTask(const agent::Task& task);

    // 加载所有历史任务
    std::vector<agent::Task> LoadHistory();

    // 加载单个任务（用于回放）
    bool LoadTask(const std::string& task_id, agent::Task& task);

    // 清空历史
    bool ClearHistory();

    // 获取历史文件路径
    std::string GetHistoryPath() const;

   private:
    std::string history_path_;

    // 确保 data 目录存在
    void EnsureDataDirectory();
};

}  // namespace devops::storage