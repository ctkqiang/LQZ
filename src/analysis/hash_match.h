#ifndef ANALYSIS_HASH_MATCH_H
#define ANALYSIS_HASH_MATCH_H

#include <cstddef>
#include <string>
#include <vector>

// 哈希库比对:将提取目录内文件与外部哈希库(如违规内容哈希集)比对。
// 哈希库格式:每行一个 SHA-256(64 位小写 hex),# 开头为注释,空行忽略;
// 长度不符的行(如 32 位 MD5、40 位 SHA-1)会被跳过并在 skipped 中计数,
// 加载方应自行确认库中算法与工具一致。
namespace analysis {

struct HashSetLoadResult {
    std::size_t loaded = 0;
    std::size_t skipped = 0;  // 非 64 位 hex 的行数
};

struct HashMatch {
    std::string file;    // 命中的文件相对路径
    std::string sha256;  // 该文件的 SHA-256
};

bool LoadHashSet(const std::string& path, std::vector<std::string>& out,
                 HashSetLoadResult& result, std::string& errorOut);

// 递归计算目录内文件 SHA-256 并比对;跳过 manifest.json/custody.log
bool MatchDirectory(const std::string& rootDir,
                    const std::vector<std::string>& hashSet,
                    std::vector<HashMatch>& out, std::string& errorOut);

// 比对结果写入 hash_matches.json(作为分析产物)
bool WriteMatchesJson(const std::string& path,
                      const std::vector<HashMatch>& matches,
                      std::string& errorOut);

}  // namespace analysis

#endif
