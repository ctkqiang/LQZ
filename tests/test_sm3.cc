// SM3 国密算法测试:官方标准测试向量(GB/T 32905-2016 附录 A)
#include <string>

#include "test_framework.h"
#include "util/sm3.h"

TEST_GROUP(sm3_empty_message) {
    // SM3("") = 1ab21d8355cfa17f8e61194831e81a8f22bec8c728fefb747ed035eb5082aa2b
    CHECK_EQ(util::Sm3Hex(""),
             "1ab21d8355cfa17f8e61194831e81a8f22bec8c728fefb747ed035eb5082aa2b");
}

TEST_GROUP(sm3_abc) {
    // SM3("abc") = 66c7f0f462eeedd9d1f2d46bdc10e4e24167c4875cf2f7a2297da02b8f4ba8e0
    CHECK_EQ(util::Sm3Hex("abc"),
             "66c7f0f462eeedd9d1f2d46bdc10e4e24167c4875cf2f7a2297da02b8f4ba8e0");
}

TEST_GROUP(sm3_64_bytes) {
    // SM3("abcd" 重复 16 次,共 64 字节)
    // = debe9ff92275b8a138604889c18e5a4d6fdb70e5387e5765293dcba39c0c5732
    std::string message;
    for (int i = 0; i < 16; ++i) message += "abcd";
    CHECK_EQ(util::Sm3Hex(message),
             "debe9ff92275b8a138604889c18e5a4d6fdb70e5387e5765293dcba39c0c5732");
}

TEST_GROUP(sm3_streaming_equals_oneshot) {
    // 分块喂入与一次性喂入结果一致(跨块边界:55 字节块刚好跨两个分组)
    const std::string message =
        "0123456789abcdef0123456789abcdef0123456789abcdef01234567";
    util::Sm3 hasher;
    hasher.Update(message.data(), 10);
    hasher.Update(message.data() + 10, 20);
    hasher.Update(message.data() + 30, message.size() - 30);
    const auto digest = hasher.Final();
    // 手动转 hex 与 OneShot 对比
    std::string hex;
    for (unsigned char byte : digest) {
        static const char* digits = "0123456789abcdef";
        hex.push_back(digits[byte >> 4]);
        hex.push_back(digits[byte & 0x0f]);
    }
    CHECK_EQ(hex, util::Sm3Hex(message));
    // 对象可复用:再算一次结果不变
    CHECK_EQ(util::Sm3Hex(message), util::Sm3Hex(message));
}
