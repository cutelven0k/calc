#include <calc/app.h>
#if defined(CALC_HAS_POSTGRES)
#include <calc/pg_store.h>
#endif

#include <nlohmann/json.hpp>

#include <cstdlib>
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
        const char* conninfo_env = std::getenv("CALC_PG_CONNINFO");
        if (conninfo_env != nullptr && conninfo_env[0] != '\0') {
#if defined(CALC_HAS_POSTGRES)
            const std::string conninfo(conninfo_env);
            calc::PgStore store(conninfo);
            calc::App app(cache, store);
            return app.run(argc, argv);
#else
            write_internal_error("PostgreSQL support is not enabled in this build");
            return 3;
#endif
        }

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
