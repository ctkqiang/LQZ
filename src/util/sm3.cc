#include "util/sm3.h"

#include <cstring>
#include <fstream>

// SM3 实现依据 GB/T 32905-2016(与 GM/T 0004-2012 一致)。
// 消息长度按 <2^64 位处理,与标准一致;补位规则:0x80 + 若干 0 + 64 位大端比特长度。
namespace util {
namespace {

// 初始向量 IV
constexpr std::uint32_t kIv[8] = {0x7380166fu, 0x4914b2b9u, 0x172442d7u,
                                  0xda8a0600u, 0xa96f30bcu, 0x163138aau,
                                  0xe38dee4du, 0xb0fb0e4eu};
// Tj:0<=j<=15 用 0x79cc4519,16<=j<=63 用 0x7a879d8a
constexpr std::uint32_t kTjLow = 0x79cc4519u;
constexpr std::uint32_t kTjHigh = 0x7a879d8au;

inline std::uint32_t Rotl(std::uint32_t x, int n) {
    return (x << n) | (x >> (32 - n));
}

// P0(X) = X ^ (X <<< 9) ^ (X <<< 17)
inline std::uint32_t P0(std::uint32_t x) {
    return x ^ Rotl(x, 9) ^ Rotl(x, 17);
}

// P1(X) = X ^ (X <<< 15) ^ (X <<< 23)
inline std::uint32_t P1(std::uint32_t x) {
    return x ^ Rotl(x, 15) ^ Rotl(x, 23);
}

// 布尔函数 FF_j:j<16 为异或,否则为多数函数
inline std::uint32_t FF(std::uint32_t x, std::uint32_t y, std::uint32_t z,
                        int j) {
    return (j < 16) ? (x ^ y ^ z) : ((x & y) | (x & z) | (y & z));
}

// 布尔函数 GG_j:j<16 为异或,否则为选择函数
inline std::uint32_t GG(std::uint32_t x, std::uint32_t y, std::uint32_t z,
                        int j) {
    return (j < 16) ? (x ^ y ^ z) : ((x & y) | (~x & z));
}

inline std::uint32_t ReadBigEndian(const unsigned char* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) |
           static_cast<std::uint32_t>(p[3]);
}

inline void WriteBigEndian(std::uint32_t value, unsigned char* p) {
    p[0] = static_cast<unsigned char>(value >> 24);
    p[1] = static_cast<unsigned char>(value >> 16);
    p[2] = static_cast<unsigned char>(value >> 8);
    p[3] = static_cast<unsigned char>(value);
}

constexpr char kHexDigits[] = "0123456789abcdef";

std::string ToHex(const std::array<unsigned char, 32>& digest) {
    std::string out;
    out.reserve(64);
    for (unsigned char byte : digest) {
        out.push_back(kHexDigits[byte >> 4]);
        out.push_back(kHexDigits[byte & 0x0f]);
    }
    return out;
}

}  // namespace

Sm3::Sm3() { std::memcpy(state_, kIv, sizeof(state_)); }

void Sm3::Update(const void* data, std::size_t len) {
    const auto* input = static_cast<const unsigned char*>(data);
    bitLength_ += static_cast<std::uint64_t>(len) * 8;
    while (len > 0) {
        const std::size_t space = sizeof(buffer_) - bufferLength_;
        const std::size_t take = (len < space) ? len : space;
        std::memcpy(buffer_ + bufferLength_, input, take);
        bufferLength_ += take;
        input += take;
        len -= take;
        if (bufferLength_ == sizeof(buffer_)) {
            Transform(buffer_);
            bufferLength_ = 0;
        }
    }
}

void Sm3::Update(std::string_view data) { Update(data.data(), data.size()); }

std::array<unsigned char, 32> Sm3::Final() {
    // 补位:0x80 起头,末尾追加 64 位大端比特长度
    const std::uint64_t bitLength = bitLength_;
    unsigned char padding[72];
    // 补位长度:使 (bufferLength_ + paddingLength + 8) ≡ 0 (mod 64) 且 ≥1;
    // 结果恰在 [1,64] 区间,无需特判(bufferLength_=56 时得 64,即跨一个整块)
    const std::size_t paddingLength = 64 - ((bufferLength_ + 8) % 64);
    padding[0] = 0x80;
    std::memset(padding + 1, 0, paddingLength - 1);
    for (int i = 0; i < 8; ++i) {
        padding[paddingLength + i] =
            static_cast<unsigned char>(bitLength >> (56 - 8 * i));
    }
    Update(padding, paddingLength + 8);

    std::array<unsigned char, 32> digest{};
    for (int i = 0; i < 8; ++i) WriteBigEndian(state_[i], digest.data() + 4 * i);
    // 复位对象,可复用
    std::memcpy(state_, kIv, sizeof(state_));
    bitLength_ = 0;
    bufferLength_ = 0;
    return digest;
}

std::array<unsigned char, 32> Sm3::OneShot(std::string_view data) {
    Sm3 hasher;
    hasher.Update(data);
    return hasher.Final();
}

void Sm3::Transform(const unsigned char* block) {
    std::uint32_t w[68];
    std::uint32_t wDash[64];
    for (int j = 0; j < 16; ++j) w[j] = ReadBigEndian(block + 4 * j);
    for (int j = 16; j < 68; ++j) {
        w[j] = P1(w[j - 16] ^ w[j - 9] ^ Rotl(w[j - 3], 15)) ^
               Rotl(w[j - 13], 7) ^ w[j - 6];
    }
    for (int j = 0; j < 64; ++j) wDash[j] = w[j] ^ w[j + 4];

    std::uint32_t a = state_[0];
    std::uint32_t b = state_[1];
    std::uint32_t c = state_[2];
    std::uint32_t d = state_[3];
    std::uint32_t e = state_[4];
    std::uint32_t f = state_[5];
    std::uint32_t g = state_[6];
    std::uint32_t h = state_[7];

    for (int j = 0; j < 64; ++j) {
        const std::uint32_t t = (j < 16) ? kTjLow : kTjHigh;
        const std::uint32_t ss1 = Rotl(Rotl(a, 12) + e + Rotl(t, j % 32), 7);
        const std::uint32_t ss2 = ss1 ^ Rotl(a, 12);
        const std::uint32_t tt1 = FF(a, b, c, j) + d + ss2 + wDash[j];
        const std::uint32_t tt2 = GG(e, f, g, j) + h + ss1 + w[j];
        d = c;
        c = Rotl(b, 9);
        b = a;
        a = tt1;
        h = g;
        g = Rotl(f, 19);
        f = e;
        e = P0(tt2);
    }

    state_[0] ^= a;
    state_[1] ^= b;
    state_[2] ^= c;
    state_[3] ^= d;
    state_[4] ^= e;
    state_[5] ^= f;
    state_[6] ^= g;
    state_[7] ^= h;
}

std::string Sm3Hex(std::string_view data) { return ToHex(Sm3::OneShot(data)); }

std::string Sm3FileHex(const std::string& path, std::string& err) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        err = "无法打开文件: " + path;
        return "";
    }
    Sm3 hasher;
    char buffer[65536];
    while (file) {
        file.read(buffer, sizeof(buffer));
        const std::streamsize count = file.gcount();
        if (count > 0) hasher.Update(buffer, static_cast<std::size_t>(count));
    }
    if (!file.eof()) {
        err = "读取文件失败: " + path;
        return "";
    }
    return ToHex(hasher.Final());
}

}  // namespace util
