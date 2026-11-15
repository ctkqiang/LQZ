// 案件库测试:案件创建/去重、设备指纹登记幂等、串并案查询
#include <cstdlib>
#include <filesystem>

#include "case/case_db.h"
#include "test_framework.h"

namespace {

std::filesystem::path MakeHomeDir() {
    const auto dir =
        std::filesystem::temp_directory_path() / "lqz_test_case_db_home";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

void SetHomeEnv(const std::string& value) {
#if defined(_WIN32)
    _putenv_s("LQZ_HOME", value.c_str());
#else
    setenv("LQZ_HOME", value.c_str(), 1);
#endif
}

}  // namespace

TEST_GROUP(case_db_create_and_dedup) {
    const auto home = MakeHomeDir();
    SetHomeEnv(home.string());

    casedb::CaseRecord record;
    record.caseNumber = "A2026001";
    record.officer = "张三";
    record.unit = "某分局";
    record.note = "测试案件";
    std::string error;
    CHECK(casedb::CreateCase(record, error));
    // 重复案件编号应拒绝
    CHECK(!casedb::CreateCase(record, error));
    CHECK(!error.empty());

    std::vector<casedb::CaseRecord> cases;
    CHECK(casedb::ListCases(cases, error));
    CHECK_EQ(cases.size(), std::size_t{1});
    CHECK_EQ(cases[0].caseNumber, "A2026001");
    CHECK_EQ(cases[0].officer, "张三");
    std::filesystem::remove_all(home);
}

TEST_GROUP(case_db_device_register_and_link) {
    const auto home = MakeHomeDir();
    SetHomeEnv(home.string());

    casedb::CaseRecord record;
    record.caseNumber = "B2026002";
    std::string error;
    CHECK(casedb::CreateCase(record, error));

    casedb::DeviceFingerprint fp;
    fp.serial = "SER12345";
    fp.imei = "861234567890123";
    fp.model = "Pixel 8";
    CHECK(casedb::RegisterDevice("B2026002", fp, error));
    // 幂等:同案件同设备重复登记不追加
    CHECK(casedb::RegisterDevice("B2026002", fp, error));

    // 按 IMEI 查询命中(查询指纹只填 imei)
    casedb::DeviceFingerprint query;
    query.imei = "861234567890123";
    std::vector<casedb::DeviceLink> links;
    CHECK(casedb::QueryDevice(query, links, error));
    CHECK_EQ(links.size(), std::size_t{1});
    CHECK_EQ(links[0].caseNumber, "B2026002");
    CHECK_EQ(links[0].fingerprint.serial, "SER12345");

    // 按序列号查询同样命中
    casedb::DeviceFingerprint queryBySerial;
    queryBySerial.serial = "SER12345";
    CHECK(casedb::QueryDevice(queryBySerial, links, error));
    CHECK_EQ(links.size(), std::size_t{1});

    // 不匹配的标识无命中
    casedb::DeviceFingerprint noMatch;
    noMatch.serial = "OTHER9999";
    CHECK(casedb::QueryDevice(noMatch, links, error));
    CHECK_EQ(links.size(), std::size_t{0});

    // 空指纹登记应拒绝
    casedb::DeviceFingerprint emptyFp;
    CHECK(!casedb::RegisterDevice("B2026002", emptyFp, error));
    std::filesystem::remove_all(home);
}
