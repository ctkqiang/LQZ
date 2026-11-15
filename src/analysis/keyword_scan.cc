#include "analysis/keyword_scan.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "util/json.h"

// 匹配策略说明:
// - 仅对 ASCII 字母做大小写折叠(英文词不区分大小写),多字节 UTF-8 字节不变;
// - 折叠不改变字节长度,故折叠文本中的命中位置可原样映射回原文取上下文;
// - .db/.bin 等二进制文件不扫描(加密数据库中的命中并不可信)。
namespace analysis {
namespace {

// ASCII 大小写折叠:仅影响 [A-Z],其余字节(含 UTF-8 多字节)原样保留
std::string FoldAscii(const std::string& text) {
    std::string folded = text;
    for (char& c : folded) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return folded;
}

bool IsScannableExtension(const std::string& extension) {
    static const std::vector<std::string> kExtensions = {
        ".txt", ".log", ".csv", ".json", ".xml", ".tsv", ".md", ".sql", ".htm",
        ".html"};
    return std::find(kExtensions.begin(), kExtensions.end(), extension) !=
           kExtensions.end();
}

// 提取命中处上下文:前后各 60 字节,换行/制表折叠为空格
std::string ExtractContext(const std::string& text, std::size_t position,
                           std::size_t termLength) {
    const std::size_t radius = 60;
    std::size_t begin =
        (position > radius) ? (position - radius) : std::size_t{0};
    std::size_t end =
        std::min(text.size(), position + termLength + radius);
    // UTF-8 边界对齐:不从多字节字符中间截断(避免乱码)
    const auto isContinuation = [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
    };
    while (begin > 0 && isContinuation(text[begin])) --begin;
    while (end < text.size() && isContinuation(text[end])) ++end;
    std::string context = text.substr(begin, end - begin);
    for (char& c : context) {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    }
    return context;
}

// 扫描单个文件内容
void ScanText(const std::string& filePath, const std::string& text,
              const std::vector<KeywordRule>& rules,
              std::vector<KeywordHit>& out) {
    const std::string foldedText = FoldAscii(text);
    for (const auto& rule : rules) {
        const std::string foldedTerm = FoldAscii(rule.term);
        if (foldedTerm.empty()) continue;
        std::size_t hitsForTerm = 0;
        std::size_t position = 0;
        while ((position = foldedText.find(foldedTerm, position)) !=
               std::string::npos) {
            if (hitsForTerm >= kMaxHitsPerFileTerm) break;
            KeywordHit hit;
            hit.category = rule.category;
            hit.term = rule.term;
            hit.file = filePath;
            hit.context = ExtractContext(text, position, foldedTerm.size());
            out.push_back(std::move(hit));
            ++hitsForTerm;
            position += foldedTerm.size();
        }
    }
}

}  // namespace

bool LoadDictionary(const std::string& path, std::vector<KeywordRule>& out,
                    std::string& errorOut) {
    out.clear();
    std::ifstream file(path);
    if (!file) {
        errorOut = "无法打开词典: " + path;
        return false;
    }
    std::string line;
    std::size_t lineNo = 0;
    while (std::getline(file, line)) {
        ++lineNo;
        if (line.empty() || line[0] == '#') continue;
        const auto separator = line.find('|');
        if (separator == std::string::npos) {
            errorOut = "词典第 " + std::to_string(lineNo) +
                       " 行格式错误(应为 类别|关键字): " + line;
            return false;
        }
        KeywordRule rule;
        rule.category = line.substr(0, separator);
        rule.term = line.substr(separator + 1);
        if (rule.term.empty()) {
            errorOut = "词典第 " + std::to_string(lineNo) + " 行关键字为空";
            return false;
        }
        out.push_back(std::move(rule));
    }
    return true;
}

bool ScanDirectory(const std::string& rootDir,
                   const std::vector<KeywordRule>& rules,
                   std::vector<KeywordHit>& out, std::string& errorOut) {
    out.clear();
    if (rules.empty()) {
        errorOut = "词典为空,无可扫描关键字";
        return false;
    }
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
            continue;  // 证据文件自身不参与扫描
        }
        if (!IsScannableExtension(relativePath.extension().string())) continue;
        if (it->file_size() > kMaxScanFileSize) continue;
        std::ifstream file(it->path(), std::ios::binary);
        if (!file) continue;
        std::ostringstream buffer;
        buffer << file.rdbuf();
        ScanText(relativePath.generic_string(), buffer.str(), rules, out);
    }
    if (ec) {
        errorOut = "扫描目录失败: " + ec.message();
        return false;
    }
    return true;
}

bool WriteHitsJson(const std::string& path,
                   const std::vector<KeywordHit>& hits, std::string& errorOut) {
    util::JsonWriter w(true);
    w.BeginObject();
    w.Key("hit_count");
    w.Number(static_cast<std::int64_t>(hits.size()));
    w.Key("hits");
    w.BeginArray();
    for (const auto& hit : hits) {
        w.BeginObject();
        w.Key("category");
        w.String(hit.category);
        w.Key("term");
        w.String(hit.term);
        w.Key("file");
        w.String(hit.file);
        w.Key("context");
        w.String(hit.context);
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
