#ifndef ANALYSIS_CONTAINER_SCAN_H
#define ANALYSIS_CONTAINER_SCAN_H

#include <cstdint>
#include <string>
#include <vector>

// 疑似加密容器检测(启发式,非结论性):
// - 已知容器类扩展名(.tc/.hc/.vc/.vera/.crypt/.eds/.kdbx/.kdb/.sc/.ncx);
// - 高熵 + 512 字节对齐(常见于 TrueCrypt/VeraCrypt 卷与整盘加密镜像)。
// 命中仅表示"值得进一步核验",报告与命令行输出均会注明这一点。
namespace analysis {

struct ContainerCandidate {
    std::string file;  // 相对路径
    std::uintmax_t sizeBytes = 0;
    double entropy = 0.0;  // 前 256 字节的香农熵(bits/byte)
    std::string reason;    // 命中原因(扩展名/高熵+对齐)
};

// 单文件结果上限(防洪水)
inline constexpr std::size_t kMaxContainerCandidates = 200;

bool ScanForContainers(const std::string& rootDir,
                       std::vector<ContainerCandidate>& out,
                       std::string& errorOut);

}  // namespace analysis

#endif
