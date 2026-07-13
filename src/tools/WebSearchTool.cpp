#include "tools/WebSearchTool.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace devops::tools {
namespace {
struct ScoredResult {
    int score = 0;
    WebSearchItem item;
};

std::string Trim(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\n\r\f\v");
    if (begin == std::string::npos) {
        return "";
    }

    const auto end = value.find_last_not_of(" \t\n\r\f\v");
    return value.substr(begin, end - begin + 1);
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });

    return value;
}

std::vector<std::string> SplitWords(const std::string& query) {
    std::vector<std::string> words;
    std::istringstream input(ToLower(query));
    std::string word;

    while (input >> word) {
        words.push_back(word);
    }

    return words;
}

std::vector<WebSearchItem> BuildMockCatalog() {
    return {
        {
            "C++ language documentation",
            "https://en.cppreference.com/w/cpp",
            "Reference documentation for the C++ language and standard library.",
        },
        {
            "CMake documentation",
            "https://cmake.org/cmake/help/latest/",
            "Official documentation for configuring and building CMake projects.",
        },
        {
            "Model Context Protocol documentation",
            "https://modelcontextprotocol.io/",
            "Documentation for MCP clients, servers, transports, tools and resources.",
        },
        {
            "Git documentation",
            "https://git-scm.com/docs",
            "Official Git reference documentation and command guides.",
        },
        {
            "Clang documentation",
            "https://clang.llvm.org/docs/",
            "Documentation for Clang, clang-format and related LLVM tools.",
        },
    };
}

int CalculateScore(const WebSearchItem& item, const std::vector<std::string>& words) {
    const std::string title = ToLower(item.title);
    const std::string snippet = ToLower(item.snippet);
    const std::string url = ToLower(item.url);

    int score = 0;

    for (const auto& word : words) {
        if (title.find(word) != std::string::npos) {
            score += 3;
        }

        if (snippet.find(word) != std::string::npos) {
            score += 2;
        }

        if (url.find(word) != std::string::npos) {
            score += 1;
        }
    }

    return score;
}

}  // namespace

WebSearchResponse WebSearchTool::Search(const std::string& query, std::size_t max_results) const {
    WebSearchResponse response;
    response.provider = "mock";

    const std::string trimmed_query = Trim(query);

    if (trimmed_query.empty()) {
        response.error = "Web Search query is empty.";
        return response;
    }

    if (max_results == 0) {
        response.error = "Web search max_results must be greater than zero.";
        return response;
    }

    const auto words = SplitWords(trimmed_query);
    const auto catalog = BuildMockCatalog();

    std::vector<ScoredResult> scored_results;

    for (const auto& item : catalog) {
        const int score = CalculateScore(item, words);

        if (score > 0) {
            scored_results.push_back({score, item});
        }
    }

    std::sort(scored_results.begin(), scored_results.end(),
              [](const ScoredResult& left, const ScoredResult& right) {
                  if (left.score != right.score) {
                      return left.score > right.score;
                  }

                  return left.item.title < right.item.title;
              });

    const std::size_t result_count = std::min(max_results, scored_results.size());

    for (std::size_t index = 0; index < result_count; index++) {
        response.results.push_back(std::move(scored_results[index].item));
    }

    response.success = true;
    return response;
}
}  // namespace devops::tools
