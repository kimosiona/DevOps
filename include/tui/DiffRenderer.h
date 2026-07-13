#pragma once

#include <cstddef>
#include <string>

namespace devops::tui {

class DiffRenderer {
   public:
    // 解析 unified diff 字符串并着色
    std::string Render(const std::string& raw_diff,
                       std::size_t terminal_width = 80) const;

    // 从两段文本生成 unified diff 并着色
    std::string RenderChange(const std::string& file_path,
                             const std::string& old_text,
                             const std::string& new_text,
                             std::size_t terminal_width = 80) const;

   private:
    std::string ExtractFilePath(const std::string& diff_line) const;
    std::string RenderHunkHeader(const std::string& header) const;
    std::string RenderFileSummary(const std::string& file, int added,
                                  int removed) const;
    std::string TruncateLine(const std::string& line,
                             std::size_t max_width) const;
};

}  // namespace devops::tui
