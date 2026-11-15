#ifndef ANALYSIS_TIMELINE_H
#define ANALYSIS_TIMELINE_H

#include <string>
#include <vector>

// 统一时间线:把提取目录中可解析的来源合并成按时间排序的事件表。
// 时间来源说明(报告会注明):
// - 通话记录:设备本地时区(awk strftime 输出,非 UTC);
// - 应用安装历史:设备本地时区(dumpsys 以设备默认时区打印时间)。
namespace analysis {

struct TimelineEvent {
    std::string when;     // 排序用时间串(yyyy-MM-dd HH:mm:ss,设备本地时间)
    std::string source;   // 来源类别(通话记录/应用安装)
    std::string summary;  // 一句话描述
    std::string file;     // 来源文件相对路径
};

// 解析 formatted_call_logs.log:
// "2026-08-13 12:00:00 13800138000 120 1" → 时间/号码/时长/类型
// type:1 呼入,2 呼出,3 未接,其他原样显示
bool ParseFormattedCallLogs(const std::string& text,
                            std::vector<TimelineEvent>& out);

// 解析 app_install_history.csv(dump-app-history 产物):
// 表头 "package,event,when" + 数据行(when = yyyy-MM-dd HH:mm:ss)
bool ParseAppInstallHistory(const std::string& text,
                            std::vector<TimelineEvent>& out);

// 递归扫描提取目录,汇总所有可解析来源并排序(字典序即时间序)
bool BuildTimeline(const std::string& rootDir, std::vector<TimelineEvent>& out,
                   std::string& errorOut);

// 事件表写入 timeline.json(作为分析产物进入证据链)
bool WriteTimelineJson(const std::string& path,
                       const std::vector<TimelineEvent>& events,
                       std::string& errorOut);

}  // namespace analysis

#endif
