#include "controller.h"

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "analysis/container_scan.h"
#include "analysis/hash_match.h"
#include "analysis/keyword_scan.h"
#include "analysis/privacy_apps.h"
#include "analysis/timeline.h"
#include "case/case_db.h"
#include "evidence/evidence.h"
#include "report/report.h"
#include "util/args.h"
#include "util/json.h"
#include "version.h"

namespace {

// 操作注册表:交互菜单与 CLI 子命令共用同一份分发逻辑
struct OperationEntry {
    const char* menuId;        // 交互菜单编号
    const char* subcommand;    // CLI 子命令名
    const char* friendlyName;  // 执行中的提示语
    const char* successName;   // 成功后的提示语(空 = 不提示)
    void (Model::*run)();      // 无参执行体(connect 特判,run 为 nullptr)
    bool writesArtifacts;      // true = 操作后写 manifest/custody
};

const OperationEntry kOperations[] = {
    {"1", "dump-call-logs", "正在获取通话记录...", "通话记录已导出",
     &Model::DumpCallLogs, true},
    {"2", "dump-sms", "正在导出短信...", "短信已导出", &Model::DumpSMS, true},
    {"3", "dump-photos", "正在导出照片...", "照片已导出", &Model::DumpPhotos,
     true},
    {"4", "dump-videos", "正在导出视频...", "视频已导出", &Model::DumpVideos,
     true},
    {"5", "dump-apks", "正在导出应用...", "应用已导出", &Model::DumpApks, true},
    {"6", "dump-documents", "正在导出文档...", "文档已导出",
     &Model::DumpDocuments, true},
    {"7", "dump-sensitive", "正在提取敏感信息...", "信息提取完成",
     &Model::ExtractSensitiveInfo, true},
    {"8", "connect", "正在无线连接设备...", "无线连接完成", nullptr, false},
    {"9", "dump-network", "正在获取网络信息...", "网络信息已导出",
     &Model::GetWifiAddress, true},
    {"10", "dump-system", "正在导出系统信息...", "系统信息已导出",
     &Model::DumpSystemInfo, true},
    {"11", "dump-packages", "正在获取应用列表...", "应用列表已导出",
     &Model::ListPackages, true},
    {"12", "dump-whatsapp", "正在提取WhatsApp数据...", "WhatsApp数据已导出",
     &Model::ExtractWhatsApp, true},
    {"13", "dump-browser", "正在提取浏览器数据...", "浏览器数据已导出",
     &Model::ExtractBrowserData, true},
    {"14", "dump-notifications", "正在提取通知记录...", "通知记录已导出",
     &Model::ExtractNotifications, true},
    {"15", "extract-wechat", "正在提取微信数据...", "微信数据已导出",
     &Model::Extract微信, true},
    {"16", "triage", "正在进行现场快筛...", "现场快筛完成", &Model::Triage,
     true},
    {"17", "dump-app-history", "正在提取应用安装历史...", "应用安装历史已导出",
     &Model::DumpAppHistory, true},
};

const OperationEntry* FindByMenuId(const std::string& menuId) {
    for (const auto& entry : kOperations) {
        if (menuId == entry.menuId) return &entry;
    }
    return nullptr;
}

const OperationEntry* FindBySubcommand(const std::string& subcommand) {
    for (const auto& entry : kOperations) {
        if (subcommand == entry.subcommand) return &entry;
    }
    return nullptr;
}

// 交互模式的历史别名(照旧映射到编号)
const char* ResolveInteractiveAlias(const std::string& input) {
    if (input == "wifi") return "9";
    if (input == "sysinfo") return "10";
    if (input == "packages") return "11";
    if (input == "whatsapp") return "12";
    if (input == "browser") return "13";
    if (input == "notifications") return "14";
    if (input == "dumpsys") return "15";
    if (input == "triage") return "16";
    if (input == "apphistory") return "17";
    return input.c_str();
}

// usage 文本:退出码约定的唯一出处
const char* Usage() {
    return
        "用法: lqz <子命令> [选项]\n"
        "\n"
        "提取子命令(需设备在线):\n"
        "  triage               现场快筛(指纹/锁屏/root/最近通讯+隔离清单)\n"
        "  dump-app-history     应用安装历史(+root 时含 USB 连接历史)\n"
        "  record-screen [秒]   设备屏幕录制(自动分块,默认 60 秒)\n"
        "  dump-call-logs       导出通话记录          dump-photos       导出照片\n"
        "  dump-sms             导出短信              dump-videos       导出视频\n"
        "  dump-documents       导出文档              dump-apks         导出应用\n"
        "  dump-sensitive       提取敏感信息          dump-network      获取WiFi信息\n"
        "  dump-system          导出系统信息          dump-packages     应用列表\n"
        "  dump-whatsapp        提取WhatsApp数据      dump-browser      浏览器数据\n"
        "  dump-notifications   通知记录              extract-wechat    提取微信数据\n"
        "  connect <ip>         无线连接设备\n"
        "\n"
        "案件与串并案(无需设备):\n"
        "  case-new             新建案件(--case 必填,--officer/--unit 可选)\n"
        "  case-list            列出全部案件\n"
        "  case-register <标识> 登记设备指纹到案件(--case 必填)\n"
        "  link <标识>          串并案查询(IMEI/MEID/ICCID/序列号)\n"
        "\n"
        "分析与报告(无需设备,-i 为提取目录):\n"
        "  scan-keywords -i <目录> [--dict 词典]        关键字扫描(默认内置示例词典)\n"
        "  match-hashes -i <目录> --hash-list <库>      哈希库比对(SHA-256)\n"
        "  timeline -i <目录>                            统一时间线\n"
        "  report -i <目录> [--dict 词典] [--hash-list 库] 生成 HTML 检验报告\n"
        "  timestamp -i <目录> --tsa <URL>               RFC3161 可信时间戳\n"
        "  verify -o <目录> [--deep]                     校验 custody 链\n"
        "\n"
        "通用选项:\n"
        "  -s, --serial <序列号>   目标设备序列号(adb -s)\n"
        "  -o, --output <目录>     输出目录(默认 Datas/<子命令>;verify 时必填)\n"
        "      --json              结果以单行 JSON 输出到 stdout\n"
        "      --deep              配合 verify:逐文件校验内容哈希\n"
        "      --case <编号>       案件编号(写入 manifest/custody;triage 时自动登记)\n"
        "      --officer <姓名>    办案人\n"
        "      --unit <单位>       办案单位\n"
        "  -h, --help              显示本帮助\n"
        "  -V, --version           显示版本号\n"
        "\n"
        "退出码:\n"
        "  0  成功(含 --help/--version)\n"
        "  1  执行失败\n"
        "  2  参数错误\n"
        "  3  设备离线\n"
        "\n"
        "证据完整性:\n"
        "  每次提取后会在输出目录生成 manifest.json(文件清单 + SHA-256/SM3 双哈希)\n"
        "  与 custody.log(防篡改哈希链 + 国密 SM3 锚点)，可用 `lqz verify -o <目录>` 校验。\n"
        "  分析产物写入 <提取目录>_analysis/,不污染证据目录。\n"
        "\n"
        "无参数启动进入交互式界面。\n";
}

}  // namespace

int Controller::Run() {
    // 让 View 小助手先把屏幕擦得亮晶晶的~
    consoleUserInterface.ClearScreen();
    // 展示一个美美的欢迎标题页，就像拉开魔法舞台的帷幕~
    consoleUserInterface.DisplayHeader();

    try {
        // 让 Model 小医生去检查 ADB 工具有没有安装好哟~
        forensicDataModel.CheckAdb();
    } catch ([[maybe_unused]] const std::exception& caughtAdbCheckException) {
        // 如果检查失败，View 小助手会用红色字体伤心地报告错误
        consoleUserInterface.ShowError("ADB安装检查失败");
        return 1;
    }

    // 让 Model 小门卫检查一下有没有连接安卓设备呢~
    bool isDeviceConnected = forensicDataModel.CheckDevice();
    // View 小助手会用可爱的图标显示设备连接状态和型号哟
    consoleUserInterface.ShowDeviceStatus(isDeviceConnected,
                                          forensicDataModel.GetDeviceModel());
    // 展示一个小帮助菜单，就像递给用户一本魔法说明书~
    consoleUserInterface.DisplayHelp();

    // 如果没有检测到设备，View 小助手会用红色字体提醒我们哟
    if (!isDeviceConnected) {
        consoleUserInterface.ShowError("未检测到手机设备");
        return 0;
    }

    // 准备一个小本子，用来记录用户输入的命令哒
    std::string userInputCommand;
    // 进入一个魔法循环，直到用户说退出哟
    while (true) {
        // View 小助手会用粉色提示符提示用户输入命令哒
        consoleUserInterface.GetInput("\n  >> ", userInputCommand);

        try {
            // 如果输入的是 exit 或 0，就像小仙子要回家啦~
            if (userInputCommand == "exit" || userInputCommand == "0") {
                consoleUserInterface.ShowMessage(
                    "正在退出程序...", consoleUserInterface.YELLOW);
                break;
            }
            // 如果输入 clear，View 小助手会把屏幕擦得像新的一样哟
            if (userInputCommand == "clear") {
                consoleUserInterface.ClearScreen();
                continue;
            }
            // 如果输入 about，View 小助手会重新展示欢迎标题页哒
            if (userInputCommand == "about") {
                consoleUserInterface.DisplayHeader();
                continue;
            }
            // 如果输入 help 或 ?，View 小助手会再次展示帮助菜单哟
            if (userInputCommand == "help" || userInputCommand == "?") {
                consoleUserInterface.DisplayHelp();
                continue;
            }

            // 通过操作注册表分发(交互与 CLI 共用同一份逻辑)
            const char* menuId = ResolveInteractiveAlias(userInputCommand);
            if (runOperation(menuId, false) == -1) {
                consoleUserInterface.ShowError(
                    "未知命令，输入 'help' 或 '?' 查看可用命令");
            }

            // 检查一下设备连接状态，如果断开就结束魔法哟
            if (!forensicDataModel.CheckDevice()) {
                consoleUserInterface.ShowError("设备连接已断开");
                break;
            }
        } catch (const std::exception& caughtException) {
            // 如果执行命令时出错，View 小助手会用红色字体报告错误信息哒
            consoleUserInterface.ShowError(
                std::string("执行命令时出错: ") + caughtException.what());
        }
    }
    return 0;
}

// 交互与 CLI 共享的执行体:menuId 找不到返回 -1,执行失败返回 1,成功 0
int Controller::runOperation(const std::string& menuId, bool jsonMode) {
    const OperationEntry* entry = FindByMenuId(menuId);
    if (entry == nullptr) return -1;

    lastCliError_.clear();
    if (!jsonMode) {
        consoleUserInterface.ShowMessage(entry->friendlyName,
                                         View::BLUE);
    }
    try {
        if (entry->run != nullptr) {
            (forensicDataModel.*(entry->run))();
        } else {
            // connect 特判:CLI 有 IP 参数,交互模式读输入
            if (!pendingConnectIp_.empty()) {
                forensicDataModel.ConnectWirelessly(pendingConnectIp_);
                pendingConnectIp_.clear();
            } else {
                forensicDataModel.ConnectWirelessly();
            }
        }
    } catch (const std::exception& caughtException) {
        lastCliError_ =
            std::string("执行命令时出错: ") + caughtException.what();
        if (!jsonMode) consoleUserInterface.ShowError(lastCliError_);
        return 1;
    }

    // 证据记录:取证合规的核心一步
    if (entry->writesArtifacts) {
        std::string evidenceError;
        std::string manifestSha256;
        std::size_t artifactCount = 0;
        if (!forensicDataModel.RecordEvidence(entry->subcommand, evidenceError,
                                              &manifestSha256,
                                              &artifactCount)) {
            lastCliError_ = "证据记录失败: " + evidenceError;
            if (!jsonMode) consoleUserInterface.ShowError(lastCliError_);
            return 1;
        }
        lastManifestSha256_ = manifestSha256;
        lastArtifactCount_ = artifactCount;
    } else if (!forensicDataModel.LastCommandSucceeded()) {
        lastCliError_ = "操作失败";
        if (!jsonMode) consoleUserInterface.ShowError(lastCliError_);
        return 1;
    }

    if (!jsonMode && entry->successName[0] != '\0') {
        consoleUserInterface.ShowSuccess(entry->successName);
    }
    return 0;
}

// --json 结果输出(stdout 唯一内容)
void Controller::emitJsonResult(const std::string& command, int exitCode,
                                bool withArtifacts) {
    util::JsonWriter w(false);
    w.BeginObject();
    if (exitCode == 0) {
        w.Key("status");
        w.String("ok");
        w.Key("command");
        w.String(command);
        w.Key("exit_code");
        w.Number(static_cast<std::int64_t>(0));
        if (withArtifacts) {
            w.Key("output_dir");
            w.String(lastOutputRoot_);
            w.Key("manifest");
            w.String(lastOutputRoot_ + "/manifest.json");
            w.Key("manifest_sha256");
            w.String(lastManifestSha256_);
            w.Key("artifacts");
            w.Number(static_cast<std::int64_t>(lastArtifactCount_));
        }
        if (!lastCaseLinks_.empty()) {
            w.Key("case_links");
            w.BeginArray();
            for (const auto& summary : lastCaseLinks_) w.String(summary);
            w.EndArray();
        }
    } else {
        w.Key("status");
        w.String("error");
        w.Key("command");
        w.String(command);
        w.Key("exit_code");
        w.Number(static_cast<std::int64_t>(exitCode));
        w.Key("message");
        w.String(lastCliError_);
    }
    w.EndObject();
    std::cout << w.Take() << "\n";
}

int Controller::RunCli(int argc, char* argv[]) {
    Controller controller;
    // 记录可执行文件目录,用于定位内置词典等发布资源
    if (argc > 0 && argv[0] != nullptr) {
        controller.exeDir_ =
            std::filesystem::path(argv[0]).parent_path().string();
    }
    return controller.runCliImpl(argc, argv);
}

std::string Controller::ResolveDefaultDict() const {
    const std::string cwdRelative = "dict/builtin_categories.txt";
    if (std::filesystem::exists(cwdRelative)) return cwdRelative;
    if (!exeDir_.empty()) {
        const std::string exeRelative = exeDir_ + "/dict/builtin_categories.txt";
        if (std::filesystem::exists(exeRelative)) return exeRelative;
    }
    return cwdRelative;  // 都不存在:交由 LoadDictionary 报出明确错误
}

int Controller::runCliImpl(int argc, char* argv[]) {
    // 1) 解析参数
    util::ParsedArgs args;
    std::string parseError;
    if (util::ParseArgs(argc, argv, args, parseError) != 0) {
        std::cerr << "参数错误: " << parseError << "\n\n" << Usage();
        return 2;
    }
    if (args.helpFlag || args.command == "help") {
        std::cout << Usage();
        return 0;
    }
    if (args.versionFlag || args.command == "version") {
        std::cout << "lqz " << LQZ_VERSION_STRING << "\n";
        return 0;
    }
    if (args.command.empty()) {
        std::cerr << "缺少子命令\n\n" << Usage();
        return 2;
    }

    // 案件上下文:写入本次 manifest/custody
    forensicDataModel.SetCaseContext(args.caseNumber, args.officer, args.unit);

    // 2) verify:校验 custody 链(无需设备)
    if (args.command == "verify") {
        if (args.outputDir.empty()) {
            std::cerr << "verify 需要 -o <输出目录>\n";
            return 2;
        }
        const auto report = evidence::VerifyChain(args.outputDir, args.deepFlag);
        if (args.jsonFlag) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String(report.ok ? "ok" : "error");
            w.Key("command");
            w.String("verify");
            w.Key("valid");
            w.Bool(report.ok);
            w.Key("entries");
            w.Number(static_cast<std::int64_t>(report.entries));
            w.Key("bad");
            w.Number(static_cast<std::int64_t>(report.bad));
            w.Key("issues");
            w.BeginArray();
            for (const auto& issue : report.issues) w.String(issue);
            w.EndArray();
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            if (report.ok) {
                std::cout << "[ ok ] custody 链有效，共 " << report.entries
                          << " 条记录\n";
            } else {
                for (const auto& issue : report.issues) {
                    std::cout << "[err] " << issue << "\n";
                }
            }
        }
        return report.ok ? 0 : 1;
    }

    // 3) connect:无需设备已在线(它本身就是用来建立连接的)
    if (args.command == "connect") {
        if (args.positional.empty()) {
            std::cerr << "connect 需要设备 IP，如: lqz connect 192.168.1.10\n";
            return 2;
        }
        pendingConnectIp_ = args.positional[0];
        consoleUserInterface.SetCliMode(true);
        forensicDataModel.SetQuiet(true);
        const int rc = runOperation("8", args.jsonFlag);
        if (args.jsonFlag) emitJsonResult("connect", rc == 0 ? 0 : 1, false);
        return rc == 0 ? 0 : 1;
    }

    // 3.5) 设备无关子命令(案件库/分析/报告/时间戳)
    const int deviceLessRc = runDeviceLess(args);
    if (deviceLessRc >= 0) return deviceLessRc;

    // 3.6) record-screen:需要设备但执行体带参数,特判处理
    if (args.command == "record-screen") {
        int seconds = 60;
        if (!args.positional.empty()) {
            try {
                seconds = std::stoi(args.positional[0]);
            } catch (...) {
                seconds = 60;
            }
        }
        if (seconds <= 0) seconds = 60;
        if (!args.serial.empty()) forensicDataModel.SetDeviceSerial(args.serial);
        lastOutputRoot_ = args.outputDir.empty() ? "Datas/record-screen"
                                                 : args.outputDir;
        forensicDataModel.SetOutputRoot(lastOutputRoot_);
        forensicDataModel.SetQuiet(true);
        consoleUserInterface.SetCliMode(true);
        if (!forensicDataModel.IsDeviceOnline()) {
            lastCliError_ = "设备离线或未授权";
            if (args.jsonFlag) emitJsonResult("record-screen", 3, true);
            else std::cerr << "  [err] " << lastCliError_ << "\n";
            return 3;
        }
        forensicDataModel.RecordScreen(seconds);
        std::string evidenceError;
        std::string manifestSha256;
        std::size_t artifactCount = 0;
        if (!forensicDataModel.RecordEvidence("record-screen", evidenceError,
                                              &manifestSha256,
                                              &artifactCount)) {
            lastCliError_ = "证据记录失败: " + evidenceError;
            if (args.jsonFlag) emitJsonResult("record-screen", 1, true);
            else std::cerr << "  [err] " << lastCliError_ << "\n";
            return 1;
        }
        lastManifestSha256_ = manifestSha256;
        lastArtifactCount_ = artifactCount;
        if (args.jsonFlag) emitJsonResult("record-screen", 0, true);
        return 0;
    }

    // 4) 其余提取子命令
    const OperationEntry* entry = FindBySubcommand(args.command);
    if (entry == nullptr) {
        std::cerr << "未知子命令: " << args.command << "\n\n" << Usage();
        return 2;
    }

    if (!args.serial.empty()) forensicDataModel.SetDeviceSerial(args.serial);
    lastOutputRoot_ = args.outputDir.empty()
                          ? ("Datas/" + std::string(entry->subcommand))
                          : args.outputDir;
    forensicDataModel.SetOutputRoot(lastOutputRoot_);
    forensicDataModel.SetQuiet(true);
    consoleUserInterface.SetCliMode(true);

    // 设备在线检查(失败退出码 3)
    if (!forensicDataModel.IsDeviceOnline()) {
        lastCliError_ = "设备离线或未授权";
        if (args.jsonFlag) emitJsonResult(args.command, 3, true);
        else std::cerr << "  [err] " << lastCliError_ << "\n";
        return 3;
    }

    const int rc = runOperation(entry->menuId, args.jsonFlag);

    // triage 成功后自动串并案查询与(可选)指纹登记
    lastCaseLinks_.clear();
    if (rc == 0 && args.command == "triage") {
        const casedb::DeviceFingerprint fp =
            forensicDataModel.GetLastFingerprint();
        if (!fp.Empty()) {
            std::string queryError;
            std::vector<casedb::DeviceLink> links;
            if (casedb::QueryDevice(fp, links, queryError) && !links.empty()) {
                for (const auto& link : links) {
                    lastCaseLinks_.push_back(
                        "案件 " + link.caseNumber + "(首次登记 " +
                        link.firstSeenUtc + ")");
                    if (!args.jsonFlag) {
                        std::cout << "  [ * ] 串并案命中:案件 " << link.caseNumber
                                  << "(首次登记 " << link.firstSeenUtc
                                  << ")\n";
                    }
                }
            }
        } else if (!args.jsonFlag) {
            std::cout << "  [warn] 未取到设备指纹(现代设备常限制读取),"
                         "无法串并案查询\n";
        }
        if (!args.caseNumber.empty()) {
            std::string registerError;
            if (casedb::RegisterDevice(args.caseNumber, fp, registerError)) {
                if (!args.jsonFlag) {
                    std::cout << "  [ ok ] 设备指纹已登记到案件 "
                              << args.caseNumber << "\n";
                }
            } else if (!args.jsonFlag) {
                std::cout << "  [warn] 指纹登记失败: " << registerError << "\n";
            }
        }
    }

    if (args.jsonFlag) emitJsonResult(args.command, rc == 0 ? 0 : 1, true);
    return rc == 0 ? 0 : 1;
}

// 分析输出目录约定:<提取目录>_analysis(分析产物不写入证据目录,
// 保证 custody 链与 manifest 不被污染)
std::string Controller::AnalysisDirFor(const std::string& outputDir) {
    return outputDir + "_analysis";
}

namespace {

// 从 manifest.json 文本中提取顶层字符串字段(needle 风格,与 evidence 模块一致)
std::string ExtractManifestField(const std::string& text,
                                 std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\": \"";
    const auto pos = text.find(needle);
    if (pos == std::string::npos) return "";
    const auto end = text.find('"', pos + needle.size());
    if (end == std::string::npos) return "";
    return text.substr(pos + needle.size(), end - pos - needle.size());
}

// 收集提取目录内包列表日志(installed_apps.log / packages.log),供特征表扫描
std::string CollectPackageLogs(const std::string& rootDir) {
    std::string combined;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             rootDir, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         it != end; ++it) {
        if (!it->is_regular_file()) continue;
        const std::string name = it->path().filename().string();
        if (name != "installed_apps.log" && name != "packages.log") continue;
        if (it->file_size() > 2ull * 1024 * 1024) continue;
        std::ifstream file(it->path());
        std::ostringstream buffer;
        buffer << file.rdbuf();
        combined += buffer.str();
        combined += "\n";
    }
    return combined;
}

}  // namespace

// 设备无关子命令分发:案件库(case-new/case-list/case-register/link)与
// 分析类(scan-keywords/match-hashes/timeline/report/timestamp)。
// 不认识子命令返回 -1,交由调用方继续处理。
int Controller::runDeviceLess(const util::ParsedArgs& args) {
    const bool json = args.jsonFlag;
    auto fail = [&](const std::string& message, int exitCode = 1) {
        lastCliError_ = message;
        if (json) emitJsonResult(args.command, exitCode, false);
        else std::cerr << "  [err] " << message << "\n";
        return exitCode;
    };

    // ---- case-new ----
    if (args.command == "case-new") {
        if (args.caseNumber.empty()) {
            std::cerr << "case-new 需要 --case <案件编号>\n";
            return 2;
        }
        casedb::CaseRecord record;
        record.caseNumber = args.caseNumber;
        record.officer = args.officer;
        record.unit = args.unit;
        for (const auto& part : args.positional) {
            if (!record.note.empty()) record.note += " ";
            record.note += part;
        }
        std::string error;
        if (!casedb::CreateCase(record, error)) return fail(error);
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("case-new");
            w.Key("case_number");
            w.String(record.caseNumber);
            w.Key("db");
            w.String(casedb::DbPath());
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 案件已创建: " << record.caseNumber << "\n";
        }
        return 0;
    }

    // ---- case-list ----
    if (args.command == "case-list") {
        std::vector<casedb::CaseRecord> cases;
        std::string error;
        if (!casedb::ListCases(cases, error)) return fail(error);
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("case-list");
            w.Key("cases");
            w.BeginArray();
            for (const auto& item : cases) {
                w.BeginObject();
                w.Key("case_number");
                w.String(item.caseNumber);
                w.Key("officer");
                w.String(item.officer);
                w.Key("unit");
                w.String(item.unit);
                w.Key("note");
                w.String(item.note);
                w.Key("created_utc");
                w.String(item.createdUtc);
                w.EndObject();
            }
            w.EndArray();
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else if (cases.empty()) {
            std::cout << "[ ok ] 案件库为空(可用 case-new 创建案件)\n";
        } else {
            for (const auto& item : cases) {
                std::cout << "  - " << item.caseNumber
                          << (item.officer.empty() ? "" : " 办案人:" + item.officer)
                          << (item.unit.empty() ? "" : " 单位:" + item.unit)
                          << " 创建:" << item.createdUtc << "\n";
            }
        }
        return 0;
    }

    // ---- case-register <标识> ----
    if (args.command == "case-register") {
        if (args.caseNumber.empty() || args.positional.empty()) {
            std::cerr << "case-register 需要 --case <案件编号> <设备标识>\n";
            return 2;
        }
        const std::string& value = args.positional[0];
        casedb::DeviceFingerprint fp;
        fp.imei = fp.meid = fp.iccid = fp.serial = value;
        std::string error;
        if (!casedb::RegisterDevice(args.caseNumber, fp, error)) {
            return fail(error);
        }
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("case-register");
            w.Key("case_number");
            w.String(args.caseNumber);
            w.Key("identifier");
            w.String(value);
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 设备标识已登记到案件 " << args.caseNumber << "\n";
        }
        return 0;
    }

    // ---- link <标识> ----
    if (args.command == "link") {
        if (args.positional.empty()) {
            std::cerr << "link 需要设备标识(IMEI/MEID/ICCID/序列号)\n";
            return 2;
        }
        const std::string& value = args.positional[0];
        casedb::DeviceFingerprint fp;
        fp.imei = fp.meid = fp.iccid = fp.serial = value;
        std::vector<casedb::DeviceLink> links;
        std::string error;
        if (!casedb::QueryDevice(fp, links, error)) return fail(error);
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("link");
            w.Key("identifier");
            w.String(value);
            w.Key("hit_count");
            w.Number(static_cast<std::int64_t>(links.size()));
            w.Key("links");
            w.BeginArray();
            for (const auto& link : links) {
                w.BeginObject();
                w.Key("case_number");
                w.String(link.caseNumber);
                w.Key("first_seen_utc");
                w.String(link.firstSeenUtc);
                w.EndObject();
            }
            w.EndArray();
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else if (links.empty()) {
            std::cout << "[ ok ] 未发现历史案件关联\n";
        } else {
            std::cout << "[ * ] 串并案命中 " << links.size() << " 起历史案件:\n";
            for (const auto& link : links) {
                std::cout << "      - 案件 " << link.caseNumber << "(首次登记 "
                          << link.firstSeenUtc << ")\n";
            }
        }
        return 0;
    }

    // ---- scan-keywords ----
    if (args.command == "scan-keywords") {
        if (args.outputDir.empty()) {
            std::cerr << "scan-keywords 需要 -i <提取目录>\n";
            return 2;
        }
        const std::string dict = args.dictPath.empty() ? ResolveDefaultDict()
                                                       : args.dictPath;
        std::vector<analysis::KeywordRule> rules;
        std::string error;
        if (!analysis::LoadDictionary(dict, rules, error)) return fail(error);
        std::vector<analysis::KeywordHit> hits;
        if (!analysis::ScanDirectory(args.outputDir, rules, hits, error)) {
            return fail(error);
        }
        const std::string analysisDir = AnalysisDirFor(args.outputDir);
        std::filesystem::create_directories(analysisDir);
        if (!analysis::WriteHitsJson(analysisDir + "/hits.json", hits, error)) {
            return fail(error);
        }
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("scan-keywords");
            w.Key("rules");
            w.Number(static_cast<std::int64_t>(rules.size()));
            w.Key("hits");
            w.Number(static_cast<std::int64_t>(hits.size()));
            w.Key("output");
            w.String(analysisDir + "/hits.json");
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 扫描完成:规则 " << rules.size() << " 条,命中 "
                      << hits.size() << " 处,详见 " << analysisDir
                      << "/hits.json\n";
        }
        return 0;
    }

    // ---- match-hashes ----
    if (args.command == "match-hashes") {
        if (args.outputDir.empty() || args.hashListPath.empty()) {
            std::cerr << "match-hashes 需要 -i <提取目录> --hash-list <哈希库>\n";
            return 2;
        }
        std::vector<std::string> hashSet;
        analysis::HashSetLoadResult loadResult;
        std::string error;
        if (!analysis::LoadHashSet(args.hashListPath, hashSet, loadResult,
                                   error)) {
            return fail(error);
        }
        std::vector<analysis::HashMatch> matches;
        if (!analysis::MatchDirectory(args.outputDir, hashSet, matches, error)) {
            return fail(error);
        }
        const std::string analysisDir = AnalysisDirFor(args.outputDir);
        std::filesystem::create_directories(analysisDir);
        if (!analysis::WriteMatchesJson(analysisDir + "/hash_matches.json",
                                        matches, error)) {
            return fail(error);
        }
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("match-hashes");
            w.Key("loaded");
            w.Number(static_cast<std::int64_t>(loadResult.loaded));
            w.Key("skipped_lines");
            w.Number(static_cast<std::int64_t>(loadResult.skipped));
            w.Key("matches");
            w.Number(static_cast<std::int64_t>(matches.size()));
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 比对完成:库 " << loadResult.loaded << " 条"
                      << "(跳过非 64 位 hex 行 " << loadResult.skipped << "),命中 "
                      << matches.size() << " 个文件\n";
        }
        return 0;
    }

    // ---- timeline ----
    if (args.command == "timeline") {
        if (args.outputDir.empty()) {
            std::cerr << "timeline 需要 -i <提取目录>\n";
            return 2;
        }
        std::vector<analysis::TimelineEvent> events;
        std::string error;
        if (!analysis::BuildTimeline(args.outputDir, events, error)) {
            return fail(error);
        }
        const std::string analysisDir = AnalysisDirFor(args.outputDir);
        std::filesystem::create_directories(analysisDir);
        if (!analysis::WriteTimelineJson(analysisDir + "/timeline.json", events,
                                         error)) {
            return fail(error);
        }
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("timeline");
            w.Key("events");
            w.Number(static_cast<std::int64_t>(events.size()));
            w.Key("output");
            w.String(analysisDir + "/timeline.json");
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 时间线构建完成:" << events.size() << " 条事件,详见 "
                      << analysisDir << "/timeline.json\n";
        }
        return 0;
    }

    // ---- report ----
    if (args.command == "report") {
        if (args.outputDir.empty()) {
            std::cerr << "report 需要 -i <提取目录>\n";
            return 2;
        }
        report::ReportInput input;
        input.caseNumber = args.caseNumber;
        input.officer = args.officer;
        input.unit = args.unit;
        input.toolVersion = LQZ_VERSION_STRING;
        input.generatedUtc = evidence::Iso8601UtcNow();
        input.outputDir = args.outputDir;

        std::string error;
        // 设备信息:从 manifest 顶层提取(无 manifest 时留空展示为 "—")
        std::ifstream manifestFile(args.outputDir + "/manifest.json",
                                   std::ios::binary);
        if (manifestFile) {
            std::ostringstream buffer;
            buffer << manifestFile.rdbuf();
            const std::string text = buffer.str();
            input.serial = ExtractManifestField(text, "serial");
            input.deviceModel = ExtractManifestField(text, "device_model");
        }
        if (!evidence::CollectArtifacts(args.outputDir, input.artifacts,
                                        error)) {
            return fail(error);
        }
        const evidence::VerifyReport verifyReport =
            evidence::VerifyChain(args.outputDir, false);
        input.custodyVerified = verifyReport.ok;
        input.custodyEntries = verifyReport.entries;
        input.custodyIssues = verifyReport.issues;

        // 关键字:词典缺失且未显式指定时降级为空命中(报告仍可生成);
        // 显式指定的词典必须可用
        const std::string dict = args.dictPath.empty() ? ResolveDefaultDict()
                                                       : args.dictPath;
        std::vector<analysis::KeywordRule> rules;
        if (analysis::LoadDictionary(dict, rules, error)) {
            if (!analysis::ScanDirectory(args.outputDir, rules,
                                         input.keywordHits, error)) {
                return fail(error);
            }
        } else if (!args.dictPath.empty()) {
            return fail(error);
        }

        if (!analysis::BuildTimeline(args.outputDir, input.timeline, error)) {
            return fail(error);
        }
        std::vector<analysis::PrivacyFlag> flags;
        analysis::ScanPackageList(CollectPackageLogs(args.outputDir), flags);
        input.privacyFlags = std::move(flags);
        if (!analysis::ScanForContainers(args.outputDir, input.containers,
                                         error)) {
            return fail(error);
        }
        if (!args.hashListPath.empty()) {
            std::vector<std::string> hashSet;
            analysis::HashSetLoadResult loadResult;
            if (!analysis::LoadHashSet(args.hashListPath, hashSet, loadResult,
                                       error)) {
                return fail(error);
            }
            if (!analysis::MatchDirectory(args.outputDir, hashSet,
                                          input.hashMatches, error)) {
                return fail(error);
            }
        }

        const std::string analysisDir = AnalysisDirFor(args.outputDir);
        std::filesystem::create_directories(analysisDir);
        const std::string reportPath = analysisDir + "/report.html";
        if (!report::GenerateHtml(input, reportPath, error)) return fail(error);

        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("report");
            w.Key("report");
            w.String(reportPath);
            w.Key("artifacts");
            w.Number(static_cast<std::int64_t>(input.artifacts.size()));
            w.Key("keyword_hits");
            w.Number(static_cast<std::int64_t>(input.keywordHits.size()));
            w.Key("timeline_events");
            w.Number(static_cast<std::int64_t>(input.timeline.size()));
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 报告已生成: " << reportPath << "\n";
        }
        return 0;
    }

    // ---- timestamp ----
    if (args.command == "timestamp") {
        if (args.outputDir.empty() || args.tsaUrl.empty()) {
            std::cerr << "timestamp 需要 -i <提取目录> --tsa <时间戳服务URL>\n";
            return 2;
        }
        if (std::system("openssl version > /dev/null 2>&1") != 0) {
            return fail("未找到 openssl(RFC3161 时间戳依赖)");
        }
        if (std::system("curl --version > /dev/null 2>&1") != 0) {
            return fail("未找到 curl(RFC3161 时间戳依赖)");
        }
        const std::string tsDir = AnalysisDirFor(args.outputDir) + "/timestamps";
        std::filesystem::create_directories(tsDir);
        std::size_t stamped = 0;
        for (const std::string& fileName :
             {"manifest.json", "custody.log"}) {
            const std::string source = args.outputDir + "/" + fileName;
            if (!std::filesystem::exists(source)) continue;
            const std::string tsq = tsDir + "/" + fileName + ".tsq";
            const std::string tsr = tsDir + "/" + fileName + ".tsr";
            if (std::system(("openssl ts -query -data \"" + source +
                             "\" -sha256 -cert -out \"" + tsq +
                             "\" > /dev/null 2>&1")
                                .c_str()) != 0) {
                return fail("openssl ts -query 失败(" + fileName + ")");
            }
            if (std::system(("curl -sS -H \"Content-Type: "
                             "application/timestamp-query\" --data-binary @\"" +
                             tsq + "\" \"" + args.tsaUrl + "\" -o \"" + tsr +
                             "\"")
                                .c_str()) != 0) {
                return fail("时间戳服务请求失败(" + args.tsaUrl + ")");
            }
            if (std::system(("openssl ts -reply -in \"" + tsr +
                             "\" -text > \"" + tsr + ".txt\" 2>&1")
                                .c_str()) != 0) {
                return fail("openssl ts -reply 校验失败(" + fileName + ")");
            }
            ++stamped;
        }
        if (json) {
            util::JsonWriter w(false);
            w.BeginObject();
            w.Key("status");
            w.String("ok");
            w.Key("command");
            w.String("timestamp");
            w.Key("stamped_files");
            w.Number(static_cast<std::int64_t>(stamped));
            w.Key("output");
            w.String(tsDir);
            w.EndObject();
            std::cout << w.Take() << "\n";
        } else {
            std::cout << "[ ok ] 已获取 " << stamped << " 个可信时间戳,详见 " << tsDir
                      << "\n";
        }
        return 0;
    }

    return -1;  // 非设备无关子命令,交回调用方
}
