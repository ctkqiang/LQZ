#include "report/report.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

// 报告为单文件 HTML:内联样式、系统字体、无任何外部资源,
// 保证离线(取证实验室常与公网隔离)可直接打开、打印或另存 PDF。
// 所有动态内容经 HtmlEscape 处理,防止提取数据中的 HTML 注入报告。
namespace report {
namespace {

std::string HtmlEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

// 哈希缩短显示(前 16 位),完整值放 title 悬停提示
std::string ShortHash(const std::string& hex) {
    return hex.size() > 16 ? hex.substr(0, 16) + "…" : hex;
}

// 隐私应用类别 → 中文标签
std::string PrivacyCategoryName(const std::string& category) {
    static const std::map<std::string, std::string> kNames = {
        {"tor", "Tor 网络"},         {"vpn", "VPN 客户端"},
        {"secure-messenger", "加密通讯"},   {"vault", "加密保险箱"},
        {"remote-admin", "远程控制"}, {"root-tool", "提权工具"},
        {"anti-forensics", "反取证工具"},
    };
    const auto it = kNames.find(category);
    return it != kNames.end() ? it->second : category;
}

std::string ArtifactTable(const std::vector<evidence::ArtifactInfo>& artifacts) {
    std::ostringstream out;
    out << "<table><thead><tr><th>#</th><th>相对路径</th><th>大小(字节)</th>"
           "<th>SHA-256</th><th>SM3</th><th>修改时间(UTC)</th></tr></thead>"
           "<tbody>\n";
    std::size_t index = 1;
    for (const auto& artifact : artifacts) {
        out << "<tr><td>" << index++ << "</td><td class=\"path\">"
            << HtmlEscape(artifact.path) << "</td><td class=\"num\">"
            << artifact.sizeBytes << "</td><td class=\"mono\" title=\""
            << HtmlEscape(artifact.sha256) << "\">"
            << ShortHash(artifact.sha256)
            << "</td><td class=\"mono\" title=\""
            << HtmlEscape(artifact.sm3) << "\">"
            << (artifact.sm3.empty() ? "—" : ShortHash(artifact.sm3))
            << "</td><td class=\"mono\">" << HtmlEscape(artifact.mtimeUtc)
            << "</td></tr>\n";
    }
    out << "</tbody></table>\n";
    return out.str();
}

std::string KeywordSection(
    const std::vector<analysis::KeywordHit>& hits) {
    if (hits.empty()) return "<p class=\"muted\">未发现命中。</p>\n";
    // 按类别分组展示
    std::ostringstream out;
    std::string currentCategory;
    bool openGroup = false;
    for (const auto& hit : hits) {
        if (hit.category != currentCategory) {
            if (openGroup) out << "</tbody></table>\n";
            currentCategory = hit.category;
            out << "<h3>类别:" << HtmlEscape(hit.category) << "</h3>\n"
                << "<table><thead><tr><th>关键字</th><th>文件</th>"
                   "<th>上下文</th></tr></thead><tbody>\n";
            openGroup = true;
        }
        out << "<tr><td class=\"term\">" << HtmlEscape(hit.term)
            << "</td><td class=\"path\">" << HtmlEscape(hit.file)
            << "</td><td class=\"context\">"
            << HtmlEscape(hit.context) << "</td></tr>\n";
    }
    if (openGroup) out << "</tbody></table>\n";
    return out.str();
}

std::string TimelineSection(
    const std::vector<analysis::TimelineEvent>& events) {
    if (events.empty()) return "<p class=\"muted\">无可解析时间线数据。</p>\n";
    std::ostringstream out;
    out << "<table><thead><tr><th>时间</th><th>来源</th><th>内容</th>"
           "<th>来源文件</th></tr></thead><tbody>\n";
    for (const auto& event : events) {
        out << "<tr><td class=\"mono\">" << HtmlEscape(event.when)
            << "</td><td>" << HtmlEscape(event.source)
            << "</td><td>" << HtmlEscape(event.summary)
            << "</td><td class=\"path\">" << HtmlEscape(event.file)
            << "</td></tr>\n";
    }
    out << "</tbody></table>\n"
        << "<p class=\"muted\">时区说明:通话记录与应用安装历史均为设备本地时间;"
           "建议结合 dump-system 记录的设备时钟偏移使用。</p>\n";
    return out.str();
}

std::string PrivacySection(const std::vector<analysis::PrivacyFlag>& flags) {
    if (flags.empty())
        return "<p class=\"muted\">未发现特征表内应用(特征表为启发式,"
               "非穷尽,未命中不代表无风险)。</p>\n";
    std::ostringstream out;
    out << "<table><thead><tr><th>类别</th><th>应用</th><th>包名</th>"
           "</tr></thead><tbody>\n";
    for (const auto& flag : flags) {
        out << "<tr><td>" << PrivacyCategoryName(flag.category)
            << "</td><td>" << HtmlEscape(flag.name)
            << "</td><td class=\"mono\">" << HtmlEscape(flag.package)
            << "</td></tr>\n";
    }
    out << "</tbody></table>\n";
    return out.str();
}

std::string ContainerSection(
    const std::vector<analysis::ContainerCandidate>& candidates) {
    if (candidates.empty())
        return "<p class=\"muted\">未发现疑似加密容器。</p>\n";
    std::ostringstream out;
    out << "<table><thead><tr><th>文件</th><th>大小(字节)</th>"
           "<th>采样熵(bits/byte)</th><th>命中原因</th></tr></thead>"
           "<tbody>\n";
    for (const auto& candidate : candidates) {
        char entropyBuffer[32];
        std::snprintf(entropyBuffer, sizeof(entropyBuffer), "%.2f",
                      candidate.entropy);
        out << "<tr><td class=\"path\">" << HtmlEscape(candidate.file)
            << "</td><td class=\"num\">" << candidate.sizeBytes
            << "</td><td class=\"num\">" << entropyBuffer
            << "</td><td>" << HtmlEscape(candidate.reason)
            << "</td></tr>\n";
    }
    out << "</tbody></table>\n"
        << "<p class=\"muted\">注意:容器检测为启发式(高熵 + 块对齐 / "
           "容器类扩展名),存在误报可能,仅提示进一步核验。</p>\n";
    return out.str();
}

std::string HashMatchSection(const std::vector<analysis::HashMatch>& matches) {
    if (matches.empty()) return "<p class=\"muted\">无命中。</p>\n";
    std::ostringstream out;
    out << "<table><thead><tr><th>文件</th><th>SHA-256</th></tr></thead>"
           "<tbody>\n";
    for (const auto& match : matches) {
        out << "<tr><td class=\"path\">" << HtmlEscape(match.file)
            << "</td><td class=\"mono\" title=\"" << HtmlEscape(match.sha256)
            << "\">" << ShortHash(match.sha256) << "</td></tr>\n";
    }
    out << "</tbody></table>\n";
    return out.str();
}

const char* kCss = R"CSS(
:root { color-scheme: light; }
body {
    font-family: "PingFang SC", "Microsoft YaHei", "Noto Sans CJK SC", sans-serif;
    margin: 0; padding: 0 24px 48px; background: #f5f6f8; color: #1f2430;
    -webkit-print-color-adjust: exact; print-color-adjust: exact;
}
header.report-head {
    background: #12325c; color: #fff; margin: 0 -24px 24px; padding: 28px 32px 24px;
}
header.report-head h1 { margin: 0 0 6px; font-size: 26px; letter-spacing: 2px; }
header.report-head .sub { opacity: .85; font-size: 13px; }
section { margin-bottom: 22px; }
.card {
    background: #fff; border: 1px solid #dde2ea; border-radius: 6px;
    padding: 16px 20px; box-shadow: 0 1px 2px rgba(16,24,40,.05);
}
.card h2 {
    margin: 0 0 12px; font-size: 17px; color: #12325c;
    border-left: 4px solid #2b6cb0; padding-left: 10px;
}
.card h3 { margin: 14px 0 6px; font-size: 14px; color: #2b6cb0; }
table { width: 100%; border-collapse: collapse; font-size: 13px; }
th, td { border: 1px solid #e2e6ee; padding: 6px 9px; text-align: left; vertical-align: top; }
th { background: #eef2f8; color: #12325c; font-weight: 600; white-space: nowrap; }
tr:nth-child(even) td { background: #fafbfd; }
td.path, td.mono, td.num { word-break: break-all; }
td.mono { font-family: "SF Mono", Consolas, monospace; font-size: 12px; }
td.num { text-align: right; white-space: nowrap; }
td.term { font-weight: 600; color: #9a2b2b; white-space: nowrap; }
td.context { color: #37405a; }
.muted { color: #6b7385; font-size: 12px; }
.grid { display: flex; flex-wrap: wrap; gap: 8px 28px; font-size: 14px; }
.grid .kv b { color: #12325c; margin-right: 6px; }
.badge-ok { display: inline-block; background: #1e7d3c; color: #fff; border-radius: 3px;
            padding: 1px 8px; font-size: 12px; margin-left: 8px; }
.badge-bad { display: inline-block; background: #b3261e; color: #fff; border-radius: 3px;
             padding: 1px 8px; font-size: 12px; margin-left: 8px; }
footer { color: #6b7385; font-size: 12px; margin-top: 28px; line-height: 1.7; }
@media print {
    body { background: #fff; padding: 0; }
    header.report-head { margin: 0 0 16px; padding: 18px 8px; -webkit-print-color-adjust: exact; }
    .card { box-shadow: none; border: 1px solid #999; page-break-inside: avoid; }
    th { background: #eee !important; }
}
)CSS";

}  // namespace

bool GenerateHtml(const ReportInput& input, const std::string& path,
                  std::string& errorOut) {
    std::ostringstream out;
    out << "<!doctype html>\n<html lang=\"zh-CN\">\n<head>\n"
        << "<meta charset=\"utf-8\">\n"
        << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
        << "<title>灵取证检验报告" << (input.caseNumber.empty()
                ? std::string()
                : " - " + HtmlEscape(input.caseNumber))
        << "</title>\n<style>\n" << kCss << "\n</style>\n</head>\n<body>\n";

    // 报告头
    out << "<header class=\"report-head\">\n<h1>电子数据检验报告</h1>\n"
        << "<div class=\"sub\">由灵取证(LQZ)自动生成 · 工具版本 "
        << HtmlEscape(input.toolVersion) << " · 生成时间 "
        << HtmlEscape(input.generatedUtc) << " (UTC)</div>\n</header>\n";

    // 案件与设备信息
    out << "<section><div class=\"card\"><h2>案件与设备信息</h2>\n"
        << "<div class=\"grid\">";
    if (!input.caseNumber.empty()) {
        out << "<div class=\"kv\"><b>案件编号</b>" << HtmlEscape(input.caseNumber)
            << "</div>\n";
    }
    if (!input.officer.empty()) {
        out << "<div class=\"kv\"><b>办案人</b>" << HtmlEscape(input.officer)
            << "</div>\n";
    }
    if (!input.unit.empty()) {
        out << "<div class=\"kv\"><b>单位</b>" << HtmlEscape(input.unit)
            << "</div>\n";
    }
    out << "<div class=\"kv\"><b>设备序列号</b>"
        << (input.serial.empty() ? "—" : HtmlEscape(input.serial))
        << "</div>\n"
        << "<div class=\"kv\"><b>设备型号</b>"
        << (input.deviceModel.empty() ? "—" : HtmlEscape(input.deviceModel))
        << "</div>\n"
        << "<div class=\"kv\"><b>提取目录</b>" << HtmlEscape(input.outputDir)
        << "</div>\n</div></div></section>\n";

    // 证据完整性
    out << "<section><div class=\"card\"><h2>证据完整性";
    if (input.custodyVerified) {
        out << "<span class=\"badge-ok\">custody 链有效</span>";
    } else if (input.custodyEntries > 0) {
        out << "<span class=\"badge-bad\">校验未通过</span>";
    }
    out << "</h2>\n<p>custody 哈希链记录数:" << input.custodyEntries
        << ";每个文件均记录 SHA-256 与 SM3 双哈希。</p>\n";
    if (!input.custodyIssues.empty()) {
        out << "<ul>\n";
        for (const auto& issue : input.custodyIssues) {
            out << "<li class=\"muted\">" << HtmlEscape(issue) << "</li>\n";
        }
        out << "</ul>\n";
    }
    out << "</div></section>\n";

    // 提取文件清单
    out << "<section><div class=\"card\"><h2>提取文件清单("
        << input.artifacts.size() << " 个文件)</h2>\n"
        << ArtifactTable(input.artifacts) << "</div></section>\n";

    // 关键字命中
    out << "<section><div class=\"card\"><h2>关键字命中("
        << input.keywordHits.size() << " 处)</h2>\n"
        << KeywordSection(input.keywordHits) << "</div></section>\n";

    // 时间线
    out << "<section><div class=\"card\"><h2>事件时间线("
        << input.timeline.size() << " 条)</h2>\n"
        << TimelineSection(input.timeline) << "</div></section>\n";

    // 应用风险标记
    out << "<section><div class=\"card\"><h2>应用风险标记("
        << input.privacyFlags.size() << " 个)</h2>\n"
        << PrivacySection(input.privacyFlags) << "</div></section>\n";

    // 疑似加密容器
    out << "<section><div class=\"card\"><h2>疑似加密容器("
        << input.containers.size() << " 个)</h2>\n"
        << ContainerSection(input.containers) << "</div></section>\n";

    // 哈希库比对
    out << "<section><div class=\"card\"><h2>哈希库比对命中("
        << input.hashMatches.size() << " 个)</h2>\n"
        << HashMatchSection(input.hashMatches) << "</div></section>\n";

    out << "<footer>本报告由灵取证自动生成,供检验人员复核。"
           "关键字词典、哈希库与特征表需按办案单位要求配置;"
           "疑似加密容器检测为启发式,结论以人工核验为准。</footer>\n"
        << "</body>\n</html>\n";

    std::ofstream file(path, std::ios::binary);
    if (!file) {
        errorOut = "无法写入报告文件: " + path;
        return false;
    }
    file << out.str();
    if (!file) {
        errorOut = "写入报告文件失败: " + path;
        return false;
    }
    return true;
}

}  // namespace report
