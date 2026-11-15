#include "analysis/container_scan.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

// 检测逻辑(全部为启发式):
// 1. 扩展名命中 → 直接记录,熵仅作参考;
// 2. 高熵(≥7.2 bits/byte,前 256 字节采样)+ 大小为 512 的整数倍 → 记录。
//    加密容器无固定文件头,高熵 + 块对齐是经验特征,存在误报可能。
namespace analysis {
namespace {

bool IsContainerExtension(const std::string& extension) {
    static const std::vector<std::string> kExtensions = {
        ".tc",   ".hc",    ".vc",   ".vera", ".crypt",
        ".eds",  ".kdbx",  ".kdb",  ".sc",   ".ncx", ".sdv"};
    return std::find(kExtensions.begin(), kExtensions.end(), extension) !=
           kExtensions.end();
}

// 前 256 字节的香农熵(bits/byte);空文件返回 0
double SampleEntropy(const std::filesystem::path& path) {
    unsigned char sample[256];
    std::ifstream file(path, std::ios::binary);
    if (!file) return 0.0;
    file.read(reinterpret_cast<char*>(sample), sizeof(sample));
    const std::streamsize count = file.gcount();
    if (count <= 0) return 0.0;
    std::uint64_t frequencies[256] = {};
    for (std::streamsize i = 0; i < count; ++i) ++frequencies[sample[i]];
    double entropy = 0.0;
    for (std::uint64_t frequency : frequencies) {
        if (frequency == 0) continue;
        const double probability =
            static_cast<double>(frequency) / static_cast<double>(count);
        entropy -= probability * std::log2(probability);
    }
    return entropy;
}

}  // namespace

bool ScanForContainers(const std::string& rootDir,
                       std::vector<ContainerCandidate>& out,
                       std::string& errorOut) {
    out.clear();
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(
             rootDir, std::filesystem::directory_options::skip_permission_denied,
             ec),
         end;
         it != end; ++it) {
        if (!it->is_regular_file()) continue;
        const auto relativePath =
            std::filesystem::relative(it->path(), rootDir);
        if (relativePath.filename() == "manifest.json" ||
            relativePath.filename() == "custody.log") {
            continue;
        }

        ContainerCandidate candidate;
        candidate.file = relativePath.generic_string();
        candidate.sizeBytes = it->file_size();
        candidate.entropy = SampleEntropy(it->path());

        bool hit = false;
        if (IsContainerExtension(relativePath.extension().string())) {
            candidate.reason = "容器类扩展名";
            hit = true;
        } else if (candidate.entropy >= 7.2 && candidate.sizeBytes > 0 &&
                   candidate.sizeBytes % 512 == 0) {
            candidate.reason = "高熵且 512 字节对齐";
            hit = true;
        }
        if (hit) {
            out.push_back(std::move(candidate));
            if (out.size() >= kMaxContainerCandidates) break;
        }
    }
    if (ec) {
        errorOut = "扫描目录失败: " + ec.message();
        return false;
    }
    return true;
}

}  // namespace analysis
