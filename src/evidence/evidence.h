#ifndef EVIDENCE_EVIDENCE_H
#define EVIDENCE_EVIDENCE_H

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// 证据完整性模块:manifest(文件清单 + SHA-256)+ 防篡改链式 custody log + verify。
//
// 约定(第三方核验请以此为准):
// 1. JSON 键顺序固定:写入顺序即键序,verify 依赖字节级一致性。
//    custody 记录键序:index, prev_hash, timestamp_utc, event_type, operator,
//    tool_version, command, serial, device_model, manifest_sha256, artifacts,
//    case_number, officer, unit, record_sm3(后四者为 1.2 起新增,旧记录可无)。
// 2. custody 每条记录的 "hash" 字段恒为行尾字段;hash = sha256_hex(prev_hash + "|" + canonical),
//    其中 canonical 为去掉 hash 字段后的紧凑 JSON(与写入行字节一致)。
// 3. record_sm3 = sm3_hex(prev_hash + "|" + canonical),国密双哈希锚点;
//    verify 对含该字段的记录同时校验,旧记录跳过。
// 4. 首条记录为创世记录(chain_genesis,prev_hash 为 64 个 0)。
// 5. 截断链尾:若保留 manifest.json 且末条记录含 manifest_sha256,可通过对拍检出;
//    链尾完整性锚点见每次提取完成时输出的最新 hash。
namespace evidence {

struct ArtifactInfo {
    std::string path;        // 相对路径,统一用 '/' 分隔
    std::uintmax_t sizeBytes = 0;
    std::string sha256;      // 64 位小写 hex
    std::string sm3;         // 64 位小写 hex(国密 SM3 双哈希)
    std::string mtimeUtc;    // ISO-8601 UTC,如 2026-08-13T12:00:00Z
};

struct ManifestMeta {
    std::string command;      // 如 "dump-sms"
    std::string toolVersion;  // LQZ_VERSION_STRING
    std::string serial;       // adb -s 的序列号,可为空
    std::string deviceModel;  // CheckDevice 抓到的型号,可为空
    std::string caseNumber;   // 案件编号(可为空)
    std::string officer;      // 办案人(可为空)
    std::string unit;         // 办案单位(可为空)
};

// 只读扫描:递归收集 outDir 内文件清单与双哈希(不写任何文件),
// 供报告生成等分析场景使用;WriteManifest 内部复用。
// 成功时 outArtifacts 为按路径排序的文件清单;失败返回 false 并写明 errorOut。
bool CollectArtifacts(const std::filesystem::path& outDir,
                      std::vector<ArtifactInfo>& outArtifacts,
                      std::string& errorOut);

// 递归扫描 outDir 生成 manifest.json(跳过 manifest.json 自身与 custody.log)。
// 成功时 outArtifacts 为按路径排序的文件清单;失败返回 false 并写明 errorOut。
bool WriteManifest(const std::filesystem::path& outDir, const ManifestMeta& meta,
                   std::vector<ArtifactInfo>& outArtifacts,
                   std::string& errorOut);

// 追加一条 custody 记录(extraction_complete)。
// 日志不存在时先写入创世记录(chain_genesis);manifestSha256 为 manifest.json 的摘要。
bool AppendCustody(const std::filesystem::path& outDir, const ManifestMeta& meta,
                   const std::vector<ArtifactInfo>& artifacts,
                   const std::string& manifestSha256, std::string& errorOut);

struct VerifyReport {
    bool ok = false;
    std::size_t entries = 0;  // 校验的 custody 记录数
    std::size_t bad = 0;      // 问题数
    std::vector<std::string> issues;
};

// 校验 custody 哈希链;deep 时额外逐文件对拍磁盘内容与 manifest 记录。
VerifyReport VerifyChain(const std::filesystem::path& outDir, bool deep);

// 时间与操作者工具
std::string Iso8601UtcNow();
std::string Iso8601FromFileTime(const std::filesystem::file_time_type& ft);
std::string GetOperatorName();  // $USER/$USERNAME,均无则 "unknown"

}  // namespace evidence

#endif
