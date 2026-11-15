#ifndef UTIL_SM3_H
#define UTIL_SM3_H

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

// SM3 密码杂凑算法(GB/T 32905-2016 / GM/T 0004-2012),零依赖实现。
// API 与 util::Sha256 保持一致(流式 Update/Final + 一次性辅助函数),
// 供证据链双哈希(SHA-256 + SM3)与国密合规场景使用。
namespace util {

class Sm3 {
   public:
    Sm3();

    // 流式喂入数据,支持分块(大文件逐块调用)
    void Update(const void* data, std::size_t len);
    void Update(std::string_view data);

    // 收尾并输出 32 字节摘要;调用后对象自动复位,可复用
    std::array<unsigned char, 32> Final();

    // 一次性摘要(小数据便捷接口)
    static std::array<unsigned char, 32> OneShot(std::string_view data);

   private:
    void Transform(const unsigned char* block);

    std::uint32_t state_[8];
    std::uint64_t bitLength_ = 0;
    unsigned char buffer_[64];
    std::size_t bufferLength_ = 0;
};

// 返回小写 64 位十六进制摘要
std::string Sm3Hex(std::string_view data);

// 分块流式计算文件摘要;失败时返回空串并在 err 中写明原因
std::string Sm3FileHex(const std::string& path, std::string& err);

}  // namespace util

#endif
