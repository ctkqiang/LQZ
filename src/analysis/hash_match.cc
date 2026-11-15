#include "analysis/hash_match.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <unordered_set>

#include "util/json.h"
#include "util/sha256.h"

namespace analysis {
namespace {

bool IsHex64(const std::string& line) {
    if (line.size() != 64) return false;
    for (char c : line) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

}  // namespace

bool LoadHashSet(const std::string& path, std::vector<std::string>& out,
                 HashSetLoadResult& result, std::string& errorOut) {
    out.clear();
    result = {};
    std::ifstream file(path);
    if (!file) {
        errorOut = "无法打开哈希库: " + path;
        return false;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        // 去掉行尾可能的 \r(Windows 编辑的库文件)
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!IsHex64(line)) {
            ++result.skipped;
            continue;
        }
        out.push_back(line);
    }
    result.loaded = out.size();
    return true;
}

bool MatchDirectory(const std::string& rootDir,
                    const std::vector<std::string>& hashSet,
                    std::vector<HashMatch>& out, std::string& errorOut) {
    out.clear();
    if (hashSet.empty()) {
        errorOut = "哈希库为空";
        return false;
    }
    const std::unordered_set<std::string> set(hashSet.begin(), hashSet.end());
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             rootDir, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         it != end; ++it) {
        if (!it->is_regular_file()) continue;
        const auto relativePath =
            std::filesystem::relative(it->path(), rootDir);
        if (relativePath.filename() == "manifest.json" ||
            relativePath.filename() == "custody.log") {
            continue;
        }
        std::string hashError;
        const std::string sha256 =
            util::Sha256FileHex(it->path().string(), hashError);
        if (sha256.empty()) {
            errorOut = hashError;
            return false;
        }
        if (set.count(sha256) != 0) {
            out.push_back({relativePath.generic_string(), sha256});
        }
    }
    if (ec) {
        errorOut = "扫描目录失败: " + ec.message();
        return false;
    }
    return true;
}

bool WriteMatchesJson(const std::string& path,
                      const std::vector<HashMatch>& matches,
                      std::string& errorOut) {
    util::JsonWriter w(true);
    w.BeginObject();
    w.Key("match_count");
    w.Number(static_cast<std::int64_t>(matches.size()));
    w.Key("matches");
    w.BeginArray();
    for (const auto& match : matches) {
        w.BeginObject();
        w.Key("file");
        w.String(match.file);
        w.Key("sha256");
        w.String(match.sha256);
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
