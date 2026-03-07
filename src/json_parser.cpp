#include <calc/json_parser.h>

#include <calc/errors.h>

#include <nlohmann/json.hpp>

namespace calc {

Request JsonRequestParser::parse_json(const std::string& content) const
{
    nlohmann::json data;
    try {
        data = nlohmann::json::parse(content);
    } catch (const nlohmann::json::parse_error& e) {
        throw InputError(InputErrorCode::json, std::string("Invalid JSON: ") + e.what());
    }

    if (!data.is_object()) {
        throw InputError(InputErrorCode::json, "JSON root must be an object");
    }
    if (!data.contains("op") || !data.at("op").is_string()) {
        throw InputError(InputErrorCode::json, "Missing or invalid 'op' field");
    }
    if (!data.contains("a") || !data.at("a").is_number_integer()) {
        throw InputError(InputErrorCode::json, "Missing or invalid 'a' field");
    }

    Request req {};
    req.op = parse_operation(data.at("op").get<std::string>());
    try {
        req.a = data.at("a").get<std::int64_t>();
    } catch (const nlohmann::json::out_of_range&) {
        throw InputError(InputErrorCode::json, "Integer out of range for 'a'");
    }

    if (data.contains("b")) {
        if (!data.at("b").is_number_integer()) {
            throw InputError(InputErrorCode::json, "Invalid 'b' field");
        }
        try {
            req.b = data.at("b").get<std::int64_t>();
        } catch (const nlohmann::json::out_of_range&) {
            throw InputError(InputErrorCode::json, "Integer out of range for 'b'");
        }
    }

    if (req.needs_b()) {
        if (!req.b.has_value()) {
            throw InputError(InputErrorCode::json, "Missing 'b' for operation: " + req.op_name());
        }
    } else if (req.b.has_value()) {
        throw InputError(InputErrorCode::json, "Unexpected 'b' for operation: " + req.op_name());
    }

    if (req.op == Operation::pow && req.b.value() < 0) {
        throw InputError(InputErrorCode::domain, "pow expects non-negative b");
    }
    if (req.op == Operation::fact && req.a < 0) {
        throw InputError(InputErrorCode::domain, "fact expects non-negative a");
    }

    return req;
}

Operation JsonRequestParser::parse_operation(const std::string& op) const
{
    const auto it = op_map_.find(op);
    if (it == op_map_.end()) {
        throw InputError(InputErrorCode::json, "Unknown operation: " + op);
    }
    return it->second;
}

} // namespace calc
