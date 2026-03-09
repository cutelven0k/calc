#include "helpers.h"
#include "service_helpers.h"

#include <calc/errors.h>

#include <filesystem>
#include <string>

TEST(AppLifecycleTests, RunIsRepeatSafeForSameInstance)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;

    const RunResult first = run_with_json_on_app(app, make_json("add", 2, 3));
    const RunResult second = run_with_json_on_app(app, make_json("add", 2, 3));

    expect_ok_i64(first, 5);
    expect_ok_i64(second, 5);
}

TEST(ServiceModeCliValidationTests, ServiceModeRejectsJsonArgument)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;
    const std::filesystem::path socket_path = make_service_socket_path();
    const RunResult result =
        run_with_args(app, { "calc", "--service", "--socket", socket_path.string(), "--json", R"({"op":"add","a":1,"b":2})" });

    expect_error(result, 1, "usage");
}

TEST(ServiceModeCliValidationTests, ServiceModeRejectsTooLongSocketPath)
{
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::nullopt);
    calc::App app;

    const std::string too_long_socket_path(256, 'x');
    const RunResult result = run_with_args(app, { "calc", "--service", "--socket", too_long_socket_path });

    expect_error(result, 3, "internal");
}

TEST(AppDbStartupTests, ConninfoWithoutPostgresBuildReturnsDbError)
{
#if defined(CALC_HAS_POSTGRES)
    GTEST_SKIP() << "Test is only meaningful when PostgreSQL support is disabled at build time.";
#else
    ScopedEnvVar conninfo_guard("CALC_PG_CONNINFO", std::string("postgresql://localhost/does_not_matter"));
    try {
        calc::App app;
        (void)app;
        FAIL() << "Expected DbError during App startup when PostgreSQL support is disabled.";
    } catch (const calc::DbError& error) {
        EXPECT_EQ(error.code(), calc::DbErrorCode::disabled);
        EXPECT_EQ(error.code_text(), "db_disabled");
        EXPECT_EQ(error.exit_status(), 4);
        EXPECT_FALSE(std::string(error.what()).empty());
    } catch (const std::exception& error) {
        FAIL() << "Expected DbError, got std::exception: " << error.what();
    } catch (...) {
        FAIL() << "Expected DbError, got unknown exception.";
    }
#endif
}
