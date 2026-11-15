# 单元测试与 mock 集成测试接线(CTest)
set(UTIL_SRC
    ${CMAKE_SOURCE_DIR}/src/util/sha256.cc
    ${CMAKE_SOURCE_DIR}/src/util/sm3.cc
    ${CMAKE_SOURCE_DIR}/src/util/json.cc
    ${CMAKE_SOURCE_DIR}/src/util/args.cc)

foreach(test_name sha256 json args custody)
    add_executable(test_${test_name}
        test_main.cc
        test_${test_name}.cc
        ${UTIL_SRC}
        ${CMAKE_SOURCE_DIR}/src/evidence/evidence.cc)
    target_include_directories(test_${test_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME unit_${test_name} COMMAND test_${test_name})
endforeach()

# SM3 国密算法(官方测试向量)
add_executable(test_sm3
    test_main.cc
    test_sm3.cc
    ${UTIL_SRC})
target_include_directories(test_sm3 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME unit_sm3 COMMAND test_sm3)

# 关键字扫描
add_executable(test_keyword
    test_main.cc
    test_keyword.cc
    ${UTIL_SRC}
    ${CMAKE_SOURCE_DIR}/src/analysis/keyword_scan.cc)
target_include_directories(test_keyword PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME unit_keyword COMMAND test_keyword)

# 案件库(串并案)
add_executable(test_case_db
    test_main.cc
    test_case_db.cc
    ${UTIL_SRC}
    ${CMAKE_SOURCE_DIR}/src/evidence/evidence.cc
    ${CMAKE_SOURCE_DIR}/src/case/case_db.cc)
target_include_directories(test_case_db PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME unit_case_db COMMAND test_case_db)

# mock adb 集成测试:通过 PATH 注入假 adb/mvt-android。
# 跳过 Windows:mock 是 POSIX sh 脚本;单测已覆盖全部逻辑。
if(NOT WIN32)
    add_test(NAME cli_integration
        COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/integration_cli.sh
                $<TARGET_FILE:phone_forensic>
                ${CMAKE_CURRENT_BINARY_DIR}/cli_integration)
    set_tests_properties(cli_integration PROPERTIES
        ENVIRONMENT "PATH=${CMAKE_CURRENT_SOURCE_DIR}/mock:$ENV{PATH}")
endif()
