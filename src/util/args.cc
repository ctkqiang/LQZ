#include "util/args.h"

namespace util {

int ParseArgs(int argc, char* argv[], ParsedArgs& out, std::string& error) {
    bool positionalOnly = false;  // "--" 之后只收位置参数
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];

        if (!positionalOnly && arg == "--") {
            positionalOnly = true;
            continue;
        }
        // 无值标志:help/version 任意位置优先
        if (!positionalOnly && (arg == "-h" || arg == "--help")) {
            out.helpFlag = true;
            continue;
        }
        if (!positionalOnly && (arg == "-V" || arg == "--version")) {
            out.versionFlag = true;
            continue;
        }
        if (!positionalOnly && arg == "--json") {
            out.jsonFlag = true;
            continue;
        }
        if (!positionalOnly && arg == "--deep") {
            out.deepFlag = true;
            continue;
        }
        // 带值标志:短形式 "-s X" 与长形式 "--serial X"
        if (!positionalOnly && (arg == "-s" || arg == "--serial")) {
            if (i + 1 >= argc) {
                error = "选项 " + arg + " 缺少参数";
                return 1;
            }
            out.serial = argv[++i];
            continue;
        }
        // -i 为 --output 的分析场景别名(scan-keywords/report 等以提取目录为输入)
        if (!positionalOnly && (arg == "-o" || arg == "--output" ||
                                arg == "-i")) {
            if (i + 1 >= argc) {
                error = "选项 " + arg + " 缺少参数";
                return 1;
            }
            out.outputDir = argv[++i];
            continue;
        }
        if (!positionalOnly && arg == "--case") {
            if (i + 1 >= argc) {
                error = "选项 --case 缺少参数";
                return 1;
            }
            out.caseNumber = argv[++i];
            continue;
        }
        if (!positionalOnly && arg == "--officer") {
            if (i + 1 >= argc) {
                error = "选项 --officer 缺少参数";
                return 1;
            }
            out.officer = argv[++i];
            continue;
        }
        if (!positionalOnly && arg == "--unit") {
            if (i + 1 >= argc) {
                error = "选项 --unit 缺少参数";
                return 1;
            }
            out.unit = argv[++i];
            continue;
        }
        if (!positionalOnly && arg == "--dict") {
            if (i + 1 >= argc) {
                error = "选项 --dict 缺少参数";
                return 1;
            }
            out.dictPath = argv[++i];
            continue;
        }
        if (!positionalOnly && arg == "--hash-list") {
            if (i + 1 >= argc) {
                error = "选项 --hash-list 缺少参数";
                return 1;
            }
            out.hashListPath = argv[++i];
            continue;
        }
        if (!positionalOnly && arg == "--tsa") {
            if (i + 1 >= argc) {
                error = "选项 --tsa 缺少参数";
                return 1;
            }
            out.tsaUrl = argv[++i];
            continue;
        }
        // 长标志 "--flag=value" 形式
        if (!positionalOnly && arg.starts_with("--serial=")) {
            out.serial = arg.substr(9);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--output=")) {
            out.outputDir = arg.substr(9);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--case=")) {
            out.caseNumber = arg.substr(7);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--officer=")) {
            out.officer = arg.substr(10);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--unit=")) {
            out.unit = arg.substr(7);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--dict=")) {
            out.dictPath = arg.substr(7);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--hash-list=")) {
            out.hashListPath = arg.substr(12);
            continue;
        }
        if (!positionalOnly && arg.starts_with("--tsa=")) {
            out.tsaUrl = arg.substr(6);
            continue;
        }
        // 其他 "-" 开头一律视为未知选项
        if (!positionalOnly && arg.starts_with("-") && arg.size() > 1) {
            error = "未知选项: " + arg;
            return 1;
        }
        // 位置参数:第一个是子命令,其余收集
        if (out.command.empty()) {
            out.command = arg;
        } else {
            out.positional.push_back(arg);
        }
    }
    return 0;
}

}  // namespace util
