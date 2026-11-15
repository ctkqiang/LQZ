#include "analysis/privacy_apps.h"

#include <algorithm>
#include <sstream>

// 特征表维护说明:仅收录可核实的公开包名(以各应用官网/商店页面为准)。
// 分类口径:
// - tor:Tor 网络相关(Orbot/Tor Browser)
// - vpn:常见 VPN 客户端
// - secure-messenger:端到端加密/阅后即焚类通讯
// - vault:加密保险箱/隐藏相册类
// - remote-admin:远程控制类(被控端常被用于远程操作设备)
// - root-tool:提权工具
// - anti-forensics:数据擦除/混淆痕迹类
namespace analysis {
namespace {

struct AppEntry {
    const char* package;
    const char* name;
    const char* category;
};

constexpr AppEntry kFeatureTable[] = {
    // Tor 网络
    {"org.torproject.android", "Orbot(Tor 代理)", "tor"},
    {"org.torproject.torbrowser", "Tor Browser", "tor"},
    {"info.guardianproject.orfox", "Orfox(Tor 浏览器)", "tor"},
    // VPN 客户端
    {"de.blinkt.openvpn", "OpenVPN for Android", "vpn"},
    {"net.openvpn.openvpn", "OpenVPN Connect", "vpn"},
    {"com.wireguard.android", "WireGuard", "vpn"},
    {"org.strongswan.android", "strongSwan(IPsec)", "vpn"},
    {"ch.protonvpn.android", "Proton VPN", "vpn"},
    {"com.expressvpn.vpn", "ExpressVPN", "vpn"},
    {"com.nordvpn.android", "NordVPN", "vpn"},
    {"com.psiphon3", "Psiphon(翻墙工具)", "vpn"},
    {"com.lantern.lantern", "Lantern", "vpn"},
    // 加密/阅后即焚通讯
    {"org.thoughtcrime.securesms", "Signal", "secure-messenger"},
    {"org.telegram.messenger", "Telegram", "secure-messenger"},
    {"im.vector.app", "Element(Matrix)", "secure-messenger"},
    {"com.wire", "Wire", "secure-messenger"},
    {"org.session.sms", "Session", "secure-messenger"},
    {"com.tencent.qq", "QQ", "secure-messenger"},
    {"com.tencent.mm", "微信", "secure-messenger"},
    // 加密保险箱/隐藏相册
    {"com.caller.show.vault", "隐私保险箱", "vault"},
    {"com.thinkyeah.galleryvault", "Gallery Vault", "vault"},
    {"com.lbe.security", "LBE 安全大师", "vault"},
    {"safebox.android", "Safe Box", "vault"},
    {"com.keepassdroid", "KeePassDroid(密码库)", "vault"},
    {"keepass2android.keepass2android", "KeePass2Android", "vault"},
    // 远程控制(被控端)
    {"com.teamviewer.quicksupport", "TeamViewer QuickSupport", "remote-admin"},
    {"com.anydesk.adcontrol.ad1", "AnyDesk 被控端", "remote-admin"},
    {"com.rustdesk", "RustDesk", "remote-admin"},
    {"com.splashtop.remote.pad", "Splashtop", "remote-admin"},
    // 提权工具
    {"com.topjohnwu.magisk", "Magisk", "root-tool"},
    {"eu.chainfire.supersu", "SuperSU", "root-tool"},
    {"com.koushikdutta.superuser", "Superuser", "root-tool"},
    // 数据擦除/反取证
    {"com.guardianapp", "Guardian Project", "anti-forensics"},
};

}  // namespace

bool ScanPackageList(const std::string& text, std::vector<PrivacyFlag>& out) {
    out.clear();
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) {
        for (const auto& entry : kFeatureTable) {
            if (line.find(entry.package) != std::string::npos) {
                // 同一包名只记录一次(包列表输出可能多行重复)
                const auto alreadyFlagged = [&]() {
                    return std::any_of(
                        out.begin(), out.end(), [&](const PrivacyFlag& flag) {
                            return flag.package == entry.package;
                        });
                };
                if (!alreadyFlagged()) {
                    out.push_back(
                        {entry.package, entry.name, entry.category});
                }
            }
        }
    }
    return true;
}

}  // namespace analysis
