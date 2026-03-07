#include <calc/app.h>
#include <calc/errors.h>

#include <nlohmann/json.hpp>

#include <exception>
#include <iostream>
#include <string_view>

int main(int argc, char** argv)
{
    const auto write_error = [](std::string_view code, std::string_view message) {
        const nlohmann::json value = {
            { "ok", false },
            { "error", code },
            { "message", message },
        };
        std::cout << value.dump() << '\n';
    };

    try {
        calc::App app;
        return app.run(argc, argv);
    } catch (const calc::AppError& e) {
        write_error(e.code_text(), e.what());
        return e.exit_status();
    } catch (const std::exception& e) {
        const calc::InternalError internal(calc::InternalErrorCode::internal, std::string(e.what()));
        write_error(internal.code_text(), e.what());
        return internal.exit_status();
    } catch (...) {
        const calc::InternalError internal(calc::InternalErrorCode::internal, "unknown exception");
        write_error(internal.code_text(), "unknown exception");
        return internal.exit_status();
    }
}
