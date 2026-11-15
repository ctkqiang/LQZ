#ifndef CASE_CASE_DB_H
#define CASE_CASE_DB_H

#include <cstdint>
#include <string>
#include <vector>

// 案件与设备指纹登记库(串并案支持),零依赖 JSONL 存储。
// 数据库位置:~/.lqz/cases.jsonl(可用 LQZ_HOME 环境变量覆盖根目录,
// 测试与多用户隔离场景使用)。
// 每行一条紧凑 JSON 记录,type 字段区分 "case" 与 "device"。
namespace casedb {

struct CaseRecord {
    std::string caseNumber;  // 案件编号(唯一键)
    std::string officer;     // 办案人
    std::string unit;        // 单位
    std::string note;        // 备注
    std::string createdUtc;  // ISO-8601 UTC
};

struct DeviceFingerprint {
    std::string imei;    // 可为空(现代设备常限制读取)
    std::string meid;    // 可为空
    std::string iccid;   // 可为空
    std::string serial;  // ro.serialno
    std::string model;   // 设备型号

    // 任一非空字段相等即视为同一设备(串并案匹配依据)
    bool Matches(const DeviceFingerprint& other) const;
    // 指纹是否全空(全空不可用于匹配)
    bool Empty() const;
};

struct DeviceLink {
    DeviceFingerprint fingerprint;
    std::string caseNumber;   // 首次登记所在案件
    std::string firstSeenUtc;  // 首次登记时间
};

// 数据库文件路径(LQZ_HOME 可覆盖;默认 ~/.lqz/cases.jsonl)
std::string DbPath();

// 追加新案件;案件编号已存在时返回 false
bool CreateCase(const CaseRecord& record, std::string& errorOut);

// 全部案件(按写入顺序)
bool ListCases(std::vector<CaseRecord>& out, std::string& errorOut);

// 登记设备指纹到案件;同一指纹已有登记时仅记录新的案件关联
bool RegisterDevice(const std::string& caseNumber,
                    const DeviceFingerprint& fingerprint, std::string& errorOut);

// 串并案查询:返回指纹任一字段(IMEI/MEID/ICCID/序列号)匹配的历史登记,
// 按时间倒序
bool QueryDevice(const DeviceFingerprint& fingerprint,
                 std::vector<DeviceLink>& out, std::string& errorOut);

}  // namespace casedb

#endif
