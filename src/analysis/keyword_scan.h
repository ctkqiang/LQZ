#ifndef ANALYSIS_KEYWORD_SCAN_H
#define ANALYSIS_KEYWORD_SCAN_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// 关键字扫描:对提取目录中的文本类文件做词典匹配(ASCII 不区分大小写,
// 中文等 UTF-8 内容按字节精确匹配),输出命中清单与上下文。
// 词典为纯文本格式:每行 "类别|关键字",# 开头为注释,空行忽略。
namespace analysis {

struct KeywordRule {
    std::string category;  // 类别标签(涉毒/涉赌/涉诈/涉恐/自定义...)
    std::string term;      // 关键字
};

struct KeywordHit {
    std::string category;
    std::string term;
    std::string file;     // 命中文件的相对路径
    std::string context;  // 命中处前后文(前后各约 60 字节,换行折叠为空格)
};

// 每文件每关键字最多记录的上限(防洪水);总命中数无上限
inline constexpr std::size_t kMaxHitsPerFileTerm = 3;
// 单文件扫描大小上限(字节);超过视为二进制/大文件,跳过
inline constexpr std::uintmax_t kMaxScanFileSize = 8ull * 1024 * 1024;

// 加载词典;格式错误时写明行号
bool LoadDictionary(const std::string& path, std::vector<KeywordRule>& out,
                    std::string& errorOut);

// 递归扫描目录下文本文件(.txt .log .csv .json .xml .tsv .md .sql .htm .html);
// 跳过 manifest.json/custody.log 证据文件自身
bool ScanDirectory(const std::string& rootDir,
                   const std::vector<KeywordRule>& rules,
                   std::vector<KeywordHit>& out, std::string& errorOut);

// 命中结果写入 hits.json(作为提取产物进入证据链)
bool WriteHitsJson(const std::string& path, const std::vector<KeywordHit>& hits,
                   std::string& errorOut);

}  // namespace analysis

#endif
