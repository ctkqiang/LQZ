// 关键字扫描测试:词典解析、中文精确匹配、ASCII 大小写不敏感、上下文提取
#include <filesystem>
#include <fstream>

#include "analysis/keyword_scan.h"
#include "test_framework.h"

namespace {

std::filesystem::path MakeTempDir(const std::string& name) {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("lqz_test_keyword_" + name);
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

void WriteFile(const std::filesystem::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file << text;
}

}  // namespace

TEST_GROUP(keyword_dictionary_parsing) {
    const auto dir = MakeTempDir("dict");
    const auto dictPath = dir / "dict.txt";
    WriteFile(dictPath,
              "# 注释行\n"
              "\n"
              "涉诈|兼职刷单\n"
              "涉毒|冰毒\n");
    std::vector<analysis::KeywordRule> rules;
    std::string error;
    CHECK(analysis::LoadDictionary(dictPath.string(), rules, error));
    CHECK_EQ(rules.size(), std::size_t{2});
    CHECK_EQ(rules[0].category, "涉诈");
    CHECK_EQ(rules[0].term, "兼职刷单");
    CHECK_EQ(rules[1].term, "冰毒");

    // 格式错误行:缺少分隔符
    WriteFile(dictPath, "坏格式行\n");
    CHECK(!analysis::LoadDictionary(dictPath.string(), rules, error));
    CHECK(!error.empty());
    std::filesystem::remove_all(dir);
}

TEST_GROUP(keyword_scan_matches) {
    const auto dir = MakeTempDir("scan");
    const auto textPath = dir / "chat.log";
    // 中文按字节精确匹配;ASCII 不区分大小写
    WriteFile(textPath,
              "对方说:兼职刷单返利很高\n"
              "提到了 ICE and ice cream\n");
    const auto binPath = dir / "data.bin";  // 二进制扩展名不扫描
    WriteFile(binPath, "兼职刷单");

    std::vector<analysis::KeywordRule> rules = {
        {"涉诈", "兼职刷单"}, {"涉毒", "ice"}};
    std::vector<analysis::KeywordHit> hits;
    std::string error;
    CHECK(analysis::ScanDirectory(dir.string(), rules, hits, error));
    // .log 中两条命中(ice 大小写各一次,共 2 次) + 兼职刷单 1 次 = 3;
    // .bin 不参与扫描
    CHECK_EQ(hits.size(), std::size_t{3});
    std::size_t chineseHits = 0;
    std::size_t asciiHits = 0;
    for (const auto& hit : hits) {
        if (hit.term == "兼职刷单") ++chineseHits;
        if (hit.term == "ice") ++asciiHits;
    }
    CHECK_EQ(chineseHits, std::size_t{1});
    CHECK_EQ(asciiHits, std::size_t{2});
    // 上下文包含命中词
    CHECK(!hits.empty() && hits.front().context.find("兼职刷单") !=
                               std::string::npos);
    std::filesystem::remove_all(dir);
}

TEST_GROUP(keyword_hits_json_output) {
    const auto dir = MakeTempDir("hitsjson");
    const auto jsonPath = dir / "hits.json";
    std::vector<analysis::KeywordHit> hits = {
        {"涉诈", "刷单", "chat.log", "上下文:刷单返利"}};
    std::string error;
    CHECK(analysis::WriteHitsJson(jsonPath.string(), hits, error));
    std::ifstream file(jsonPath);
    std::string text((std::istreambuf_iterator<char>(file)),
                     std::istreambuf_iterator<char>());
    CHECK(text.find("\"hit_count\": 1") != std::string::npos);
    CHECK(text.find("刷单") != std::string::npos);
    std::filesystem::remove_all(dir);
}
