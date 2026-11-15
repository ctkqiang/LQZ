#ifndef ANALYSIS_PRIVACY_APPS_H
#define ANALYSIS_PRIVACY_APPS_H

#include <string>
#include <vector>

// 隐私/加密通信/远控类应用标记:扫描 `pm list packages` 输出,
// 命中内置特征表后给出类别标记,供现场快筛与报告使用。
// 说明:该表为启发式特征,非穷尽;未命中不代表设备无风险。
namespace analysis {

struct PrivacyFlag {
    std::string package;   // 命中的包名
    std::string name;      // 应用名称
    std::string category;  // 类别:tor / vpn / secure-messenger / vault /
                           // remote-admin / root-tool / anti-forensics
};

// 扫描包列表文本(如 "package:org.torproject.android" 每行一个);
// 命中内置特征表则记录;输入也可以是任意含包名的日志
bool ScanPackageList(const std::string& text, std::vector<PrivacyFlag>& out);

}  // namespace analysis

#endif
