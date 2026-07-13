#include <cctype>
#include <iostream>
#include <string>

namespace {

std::string ExtractId(const std::string& message) {
    const auto key = message.find("\"id\"");
    if (key == std::string::npos) {
        return "";
    }
    const auto colon = message.find(':', key + 4);
    if (colon == std::string::npos) {
        return "";
    }

    std::size_t begin = colon + 1;
    while (begin < message.size() && std::isspace(static_cast<unsigned char>(message[begin]))) {
        ++begin;
    }
    std::size_t end = begin;
    while (end < message.size() && std::isdigit(static_cast<unsigned char>(message[end]))) {
        ++end;
    }
    return message.substr(begin, end - begin);
}

void Respond(const std::string& id, const std::string& result) {
    std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << id << ",\"result\":" << result << "}"
              << std::endl;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc > 1 && std::string(argv[1]) == "--fail") {
        std::cerr << "fixture startup failure" << std::endl;
        return 2;
    }

    std::string message;
    while (std::getline(std::cin, message)) {
        const std::string id = ExtractId(message);
        if (message.find("\"method\":\"initialize\"") != std::string::npos) {
            Respond(id,
                    "{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{\"tools\":{}},"
                    "\"serverInfo\":{\"name\":\"fixture\",\"version\":\"1.0\"}}");
            continue;
        }
        if (message.find("\"method\":\"tools/list\"") != std::string::npos) {
            Respond(id,
                    "{\"tools\":[{\"name\":\"echo\",\"description\":\"Echo fixture text.\","
                    "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"text\":{"
                    "\"type\":\"string\"}},\"required\":[\"text\"]}}]}");
            continue;
        }
        if (message.find("\"method\":\"tools/call\"") != std::string::npos) {
            Respond(id, "{\"content\":[{\"type\":\"text\",\"text\":\"fixture: hello\"}]}");
        }
    }
    return 0;
}
