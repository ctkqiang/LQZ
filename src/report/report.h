#ifndef REPORT_REPORT_H
#define REPORT_REPORT_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "analysis/container_scan.h"
#include "analysis/hash_match.h"
#include "analysis/keyword_scan.h"
#include "analysis/privacy_apps.h"
#include "analysis/timeline.h"
#include "evidence/evidence.h"

// 检验报告生成器:输出单文件 HTML(内联 CSS,无外部资源,离线可用,
// 浏览器打开即可打印/另存 PDF),内容含案件信息、设备信息、证据完整性、
// 提取文件清单(双哈希)、关键字命中、时间线、应用风险标记、
// 疑似加密容器与哈希库比对结果。
namespace report {

struct ReportInput {
    std::string caseNumber;  // 可为空
    std::string officer;     // 可为空
    std::string unit;        // 可为空
    std::string serial;      // 设备序列号
    std::string deviceModel;
    std::string toolVersion;
    std::string generatedUtc;
    std::string outputDir;  // 提取目录(报告内展示用)

    std::vector<evidence::ArtifactInfo> artifacts;
    std::vector<analysis::KeywordHit> keywordHits;
    std::vector<analysis::TimelineEvent> timeline;
    std::vector<analysis::PrivacyFlag> privacyFlags;
    std::vector<analysis::ContainerCandidate> containers;
    std::vector<analysis::HashMatch> hashMatches;

    bool custodyVerified = false;
    std::size_t custodyEntries = 0;
    // 证据链问题清单(校验失败时展示)
    std::vector<std::string> custodyIssues;
};

// 生成 HTML 报告文件;失败返回 false 并写明 errorOut
bool GenerateHtml(const ReportInput& input, const std::string& path,
                  std::string& errorOut);

}  // namespace report

#endif
