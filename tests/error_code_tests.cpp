#include "helpers.h"

#include <calc/errors.h>

TEST(DbErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::generic, "x").code_text(), "db");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::disabled, "x").code_text(), "db_disabled");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::connection, "x").code_text(), "db_connection");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::query, "x").code_text(), "db_query");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::schema, "x").code_text(), "db_schema");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::result, "x").code_text(), "db_result");
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::decode, "x").code_text(), "db_decode");
}

TEST(DbErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::generic, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::disabled, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::connection, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::query, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::schema, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::result, "x").exit_status(), 4);
    EXPECT_EQ(calc::DbError(calc::DbErrorCode::decode, "x").exit_status(), 4);
}

TEST(InputErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::usage, "x").code_text(), "usage");
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::json, "x").code_text(), "json");
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::domain, "x").code_text(), "domain");
}

TEST(InputErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::usage, "x").exit_status(), 1);
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::json, "x").exit_status(), 1);
    EXPECT_EQ(calc::InputError(calc::InputErrorCode::domain, "x").exit_status(), 1);
}

TEST(MathErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::op, "x").code_text(), "op");
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::div0, "x").code_text(), "div0");
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::overflow, "x").code_text(), "overflow");
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::math, "x").code_text(), "math");
}

TEST(MathErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::op, "x").exit_status(), 2);
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::div0, "x").exit_status(), 2);
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::overflow, "x").exit_status(), 2);
    EXPECT_EQ(calc::MathError(calc::MathErrorCode::math, "x").exit_status(), 2);
}

TEST(InternalErrorCodeTests, TextMappingIsStable)
{
    EXPECT_EQ(calc::InternalError(calc::InternalErrorCode::internal, "x").code_text(), "internal");
}

TEST(InternalErrorCodeTests, ExitStatusIsStable)
{
    EXPECT_EQ(calc::InternalError(calc::InternalErrorCode::internal, "x").exit_status(), 3);
}
