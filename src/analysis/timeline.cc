#include "analysis/timeline.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "util/json.h"

// 实现说明:
// - 通话记录与应用安装历史的时间均为设备本地时区(取证时建议同时记录
//   设备时钟偏移,见 dump-system 与现场快筛输出),此处原样保留并在报告注明;
// - 两类时间格式一致(yyyy-MM-dd HH:mm:ss),可排序比较。
namespace analysis {
namespace {

// 按空白切分(通话记录行格式固定,号码/时长/类型均为无空格 token)
std::vector<std::string> SplitWhitespace(const std::string& line) {
    std::istringstream stream(line);
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) tokens.push_back(std::move(token));
    return tokens;
}

std::string CallTypeName(const std::string& type) {
    if (type == "1") return "呼入";
    if (type == "2") return "呼出";
    if (type == "3") return "未接";
    return "类型" + type;
}

// 读文件内容;失败返回 false
bool ReadFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::ostringstream buffer;
    buffer << file.rdbuf();
    out = buffer.str();
    return true;
}

}  // namespace

bool ParseFormattedCallLogs(const std::string& text,
                            std::vector<TimelineEvent>& out) {
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        const auto tokens = SplitWhitespace(line);
        if (tokens.size() < 5) continue;  // 时间 日期 号码 时长 类型
        const std::string when = tokens[0] + " " + tokens[1];
        TimelineEvent event;
        event.when = when;
        event.source = "通话记录";
        event.summary = CallTypeName(tokens[4]) + ": " + tokens[2] +
                        "(时长 " + tokens[3] + " 秒)";
        out.push_back(std::move(event));
    }
    return true;
}

bool ParseAppInstallHistory(const std::string& text,
                            std::vector<TimelineEvent>& out) {
    // CSV 格式:package,event,when(when = yyyy-MM-dd HH:mm:ss)
    std::istringstream stream(text);
    std::string line;
    bool firstLine = true;
    while (std::getline(stream, line)) {
        if (firstLine) {  // 跳过表头 package,event,when
            firstLine = false;
            continue;
        }
        if (line.empty()) continue;
        std::istringstream fields(line);
        std::string package;
        std::string eventType;
        std::string when;
        std::getline(fields, package, ',');
        std::getline(fields, eventType, ',');
        std::getline(fields, when, ',');
        if (package.empty() || when.size() < 19) continue;
        TimelineEvent event;
        event.when = when;
        event.source = "应用安装";
        event.summary = (eventType == "install" ? "安装 " : "更新 ") + package;
        out.push_back(std::move(event));
    }
    return true;
}

bool BuildTimeline(const std::string& rootDir, std::vector<TimelineEvent>& out,
                   std::string& errorOut) {
    out.clear();
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             rootDir, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         it != end; ++it) {
        if (!it->is_regular_file()) continue;
        const auto relativePath =
            std::filesystem::relative(it->path(), rootDir);
        const std::string filename = relativePath.filename().string();
        std::string content;
        if ((filename == "formatted_call_logs.log" ||
             filename == "app_install_history.csv") &&
            ReadFile(it->path(), content)) {
            std::vector<TimelineEvent> events;
            if (filename == "formatted_call_logs.log") {
                ParseFormattedCallLogs(content, events);
            } else {
                ParseAppInstallHistory(content, events);
            }
            for (auto& event : events) {
                event.file = relativePath.generic_string();
                out.push_back(std::move(event));
            }
        }
    }
    if (ec) {
        errorOut = "扫描目录失败: " + ec.message();
        return false;
    }
    std::sort(out.begin(), out.end(),
              [](const TimelineEvent& a, const TimelineEvent& b) {
                  return a.when < b.when;
              });
    return true;
}

bool WriteTimelineJson(const std::string& path,
                       const std::vector<TimelineEvent>& events,
                       std::string& errorOut) {
    util::JsonWriter w(true);
    w.BeginObject();
    w.Key("event_count");
    w.Number(static_cast<std::int64_t>(events.size()));
    w.Key("timezone_note");
    w.String("通话记录与应用安装历史均为设备本地时间");
    w.Key("events");
    w.BeginArray();
    for (const auto& event : events) {
        w.BeginObject();
        w.Key("when");
        w.String(event.when);
        w.Key("source");
        w.String(event.source);
        w.Key("summary");
        w.String(event.summary);
        w.Key("file");
        w.String(event.file);
        w.EndObject();
    }
    w.EndArray();
    w.EndObject();

    std::ofstream file(path, std::ios::binary);
    if (!file) {
        errorOut = "无法写入 " + path;
        return false;
    }
    file << w.Take() << '\n';
    if (!file) {
        errorOut = "写入 " + path + " 失败";
        return false;
    }
    return true;
}

}  // namespace analysis
