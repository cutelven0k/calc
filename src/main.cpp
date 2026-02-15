#include <calc/app.h>

#include <nlohmann/json.hpp>

#include <exception>
#include <iostream>
#include <string_view>

int main(int argc, char** argv)
{
    const auto write_internal_error = [](std::string_view message) {
        const nlohmann::json value = {
            { "ok", false },
            { "error", "internal" },
            { "message", message },
        };
        std::cout << value.dump() << '\n';
    };

    try {
        calc::Cache cache;
        calc::App app(cache);
        return app.run(argc, argv);
    } catch (const std::exception& e) {
        write_internal_error(e.what());
        return 3;
    } catch (...) {
        write_internal_error("unknown exception");
        return 3;
    }
}
