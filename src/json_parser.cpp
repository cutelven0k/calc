#include <calc/json_parser.h>

#include <calc/errors.h>

#include <fstream>
#include <nlohmann/json.hpp>
#include <sstream>

namespace calc {

Request JsonRequestParser::parse_file(const std::filesystem::path& path) const
{
    try {
        if (!std::filesystem::exists(path)) {
            throw InputError("file", "File not found: " + path.string());
        }
    } catch (const std::filesystem::filesystem_error&) {
        throw InputError("file", "Failed to access path: " + path.string());
    }
    try {
        if (!std::filesystem::is_regular_file(path)) {
            throw InputError("file", "Not a regular file: " + path.string());
        }
    } catch (const std::filesystem::filesystem_error&) {
        throw InputError("file", "Failed to stat path: " + path.string());
    }

    std::ifstream input(path);
    if (!input) {
        throw InputError("file", "Failed to open file: " + path.string());
    }

    std::ostringstream buffer;
    buffer << input.rdbuf();
    if (input.bad()) {
        throw InputError("file", "Failed to read file: " + path.string());
    }

    return parse_json(buffer.str());
}

Request JsonRequestParser::parse_json(const std::string& content) const
{
    nlohmann::json data;
    try {
        data = nlohmann::json::parse(content);
    } catch (const nlohmann::json::parse_error& e) {
        throw InputError("json", std::string("Invalid JSON: ") + e.what());
    }

    if (!data.is_object()) {
        throw InputError("json", "JSON root must be an object");
    }
    if (!data.contains("op") || !data.at("op").is_string()) {
        throw InputError("json", "Missing or invalid 'op' field");
    }
    if (!data.contains("a") || !data.at("a").is_number_integer()) {
        throw InputError("json", "Missing or invalid 'a' field");
    }

    Request req {};
    req.op = parse_operation(data.at("op").get<std::string>());
    try {
        req.a = data.at("a").get<std::int64_t>();
    } catch (const nlohmann::json::out_of_range&) {
        throw InputError("json", "Integer out of range for 'a'");
    }

    if (data.contains("b")) {
        if (!data.at("b").is_number_integer()) {
            throw InputError("json", "Invalid 'b' field");
        }
        try {
            req.b = data.at("b").get<std::int64_t>();
        } catch (const nlohmann::json::out_of_range&) {
            throw InputError("json", "Integer out of range for 'b'");
        }
    }

    if (req.needs_b()) {
        if (!req.b.has_value()) {
            throw InputError("json", "Missing 'b' for operation: " + req.op_name());
        }
    } else if (req.b.has_value()) {
        throw InputError("json", "Unexpected 'b' for operation: " + req.op_name());
    }

    if (req.op == Operation::pow && req.b.value() < 0) {
        throw InputError("domain", "pow expects non-negative b");
    }
    if (req.op == Operation::fact && req.a < 0) {
        throw InputError("domain", "fact expects non-negative a");
    }

    return req;
}

Operation JsonRequestParser::parse_operation(const std::string& op) const
{
    const auto it = op_map_.find(op);
    if (it == op_map_.end()) {
        throw InputError("json", "Unknown operation: " + op);
    }
    return it->second;
}

} // namespace calc
