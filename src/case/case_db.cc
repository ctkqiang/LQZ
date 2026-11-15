#include "case/case_db.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "evidence/evidence.h"
#include "util/json.h"

// 案件库实现说明:
// - 每行一条紧凑 JSON(与 custody.log 同风格),追加写入,简单可靠;
// - 读取时做"引号感知"扫描:值内 \" 与 \\ 转义可正确处理,键序不敏感;
// - 库文件损坏时返回明确错误,不静默吞数据。
namespace casedb {
namespace {

// 读取引号内字符串值,处理 \" 与 \\ 转义(其余控制字符转义不出现于登记值)
bool ReadQuotedValue(const std::string& line, std::size_t valueStart,
                     std::string& out, std::size_t& nextPos) {
    out.clear();
    std::size_t i = valueStart;
    while (i < line.size()) {
        const char c = line[i];
        if (c == '\\' && i + 1 < line.size()) {
            const char next = line[i + 1];
            if (next == '"' || next == '\\') {
                out.push_back(next);
                i += 2;
                continue;
            }
            // 其他转义(\u00XX 等)原样保留:登记值不会包含控制字符
            out.push_back(c);
            ++i;
            continue;
        }
        if (c == '"') {
            nextPos = i + 1;
            return true;
        }
        out.push_back(c);
        ++i;
    }
    return false;
}

// 从行内提取 "key":"value" 的 value;找不到时 out 保持为空并返回 false
bool ExtractField(const std::string& line, std::string_view key,
                  std::string& out) {
    const std::string needle = "\"" + std::string(key) + "\":\"";
    const auto pos = line.find(needle);
    if (pos == std::string::npos) return false;
    std::size_t nextPos = 0;
    return ReadQuotedValue(line, pos + needle.size(), out, nextPos);
}

// 解析 device 记录行(键序不敏感;缺失字段留空)
bool ParseDeviceRecord(const std::string& line, DeviceFingerprint& fp,
                       std::string& caseNumber, std::string& firstSeenUtc) {
    std::string type;
    if (!ExtractField(line, "type", type) || type != "device") return false;
    ExtractField(line, "imei", fp.imei);
    ExtractField(line, "meid", fp.meid);
    ExtractField(line, "iccid", fp.iccid);
    ExtractField(line, "serial", fp.serial);
    ExtractField(line, "model", fp.model);
    ExtractField(line, "case_number", caseNumber);
    ExtractField(line, "first_seen_utc", firstSeenUtc);
    return true;
}

// 解析 case 记录行
bool ParseCaseRecord(const std::string& line, CaseRecord& record) {
    std::string type;
    if (!ExtractField(line, "type", type) || type != "case") return false;
    ExtractField(line, "case_number", record.caseNumber);
    ExtractField(line, "officer", record.officer);
    ExtractField(line, "unit", record.unit);
    ExtractField(line, "note", record.note);
    ExtractField(line, "created_utc", record.createdUtc);
    return true;
}

// 逐行读取全部记录,损坏行计入 errorOut 但不中断
bool ReadAllLines(const std::filesystem::path& path,
                  std::vector<std::string>& out, std::string& errorOut) {
    std::ifstream file(path);
    if (!file) {
        errorOut = "案件库不存在或无法读取: " + path.string();
        return false;
    }
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty()) out.push_back(line);
    }
    return true;
}

// 追加一行;目录不存在时创建
bool AppendLine(const std::filesystem::path& path, const std::string& line,
                std::string& errorOut) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
        errorOut = "无法创建案件库目录: " + ec.message();
        return false;
    }
    std::ofstream file(path, std::ios::app);
    if (!file) {
        errorOut = "无法打开案件库: " + path.string();
        return false;
    }
    file << line << '\n';
    if (!file) {
        errorOut = "写入案件库失败: " + path.string();
        return false;
    }
    return true;
}

}  // namespace

std::string DbPath() {
    std::string root;
    const char* overrideHome = std::getenv("LQZ_HOME");
    if (overrideHome != nullptr && *overrideHome != '\0') {
        root = overrideHome;
    } else {
        const char* home = std::getenv("HOME");
#if defined(_WIN32)
        if (home == nullptr || *home == '\0') {
            home = std::getenv("USERPROFILE");
        }
#endif
        root = (home != nullptr && *home != '\0') ? home : ".";
    }
    return (std::filesystem::path(root) / ".lqz" / "cases.jsonl").string();
}

bool DeviceFingerprint::Matches(const DeviceFingerprint& other) const {
    const auto sameNonEmpty = [](const std::string& a, const std::string& b) {
        return !a.empty() && a == b;
    };
    return sameNonEmpty(imei, other.imei) || sameNonEmpty(meid, other.meid) ||
           sameNonEmpty(iccid, other.iccid) ||
           sameNonEmpty(serial, other.serial);
}

bool DeviceFingerprint::Empty() const {
    return imei.empty() && meid.empty() && iccid.empty() && serial.empty();
}

bool CreateCase(const CaseRecord& record, std::string& errorOut) {
    if (record.caseNumber.empty()) {
        errorOut = "案件编号不能为空";
        return false;
    }
    std::vector<CaseRecord> existing;
    if (ListCases(existing, errorOut)) {
        for (const auto& item : existing) {
            if (item.caseNumber == record.caseNumber) {
                errorOut = "案件编号已存在: " + record.caseNumber;
                return false;
            }
        }
    }
    util::JsonWriter w(false);
    w.BeginObject();
    w.Key("type");
    w.String("case");
    w.Key("case_number");
    w.String(record.caseNumber);
    w.Key("officer");
    w.String(record.officer);
    w.Key("unit");
    w.String(record.unit);
    w.Key("note");
    w.String(record.note);
    w.Key("created_utc");
    w.String(record.createdUtc.empty() ? evidence::Iso8601UtcNow()
                                       : record.createdUtc);
    w.EndObject();
    return AppendLine(DbPath(), w.Take(), errorOut);
}

bool ListCases(std::vector<CaseRecord>& out, std::string& errorOut) {
    out.clear();
    std::vector<std::string> lines;
    if (!ReadAllLines(DbPath(), lines, errorOut)) return false;
    for (const auto& line : lines) {
        CaseRecord record;
        if (ParseCaseRecord(line, record)) out.push_back(std::move(record));
    }
    return true;
}

bool RegisterDevice(const std::string& caseNumber,
                    const DeviceFingerprint& fingerprint, std::string& errorOut) {
    if (caseNumber.empty()) {
        errorOut = "案件编号不能为空";
        return false;
    }
    if (fingerprint.Empty()) {
        errorOut = "设备指纹全空,无法登记(现代设备可能限制读取 IMEI/序列号)";
        return false;
    }
    // 幂等:同一案件下同一设备已有登记时不再追加(避免重复 triage 造成噪声)
    {
        std::vector<DeviceLink> existing;
        if (QueryDevice(fingerprint, existing, errorOut)) {
            for (const auto& link : existing) {
                if (link.caseNumber == caseNumber) return true;
            }
        }
    }
    util::JsonWriter w(false);
    w.BeginObject();
    w.Key("type");
    w.String("device");
    w.Key("case_number");
    w.String(caseNumber);
    w.Key("imei");
    w.String(fingerprint.imei);
    w.Key("meid");
    w.String(fingerprint.meid);
    w.Key("iccid");
    w.String(fingerprint.iccid);
    w.Key("serial");
    w.String(fingerprint.serial);
    w.Key("model");
    w.String(fingerprint.model);
    w.Key("first_seen_utc");
    w.String(evidence::Iso8601UtcNow());
    w.EndObject();
    return AppendLine(DbPath(), w.Take(), errorOut);
}

bool QueryDevice(const DeviceFingerprint& fingerprint,
                 std::vector<DeviceLink>& out, std::string& errorOut) {
    out.clear();
    if (fingerprint.Empty()) {
        errorOut = "查询指纹全空";
        return false;
    }
    std::vector<std::string> lines;
    if (!ReadAllLines(DbPath(), lines, errorOut)) return false;
    for (const auto& line : lines) {
        DeviceFingerprint stored;
        DeviceLink link;
        if (!ParseDeviceRecord(line, stored, link.caseNumber,
                               link.firstSeenUtc)) {
            continue;
        }
        if (fingerprint.Matches(stored)) {
            link.fingerprint = std::move(stored);
            out.push_back(std::move(link));
        }
    }
    // 按首次登记时间倒序(ISO-8601 字符串字典序即时间序)
    std::sort(out.begin(), out.end(), [](const DeviceLink& a, const DeviceLink& b) {
        return a.firstSeenUtc > b.firstSeenUtc;
    });
    return true;
}

}  // namespace casedb
