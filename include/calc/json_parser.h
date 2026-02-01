#pragma once
#ifndef CALC_JSON_PARSER_H
#define CALC_JSON_PARSER_H

#include <calc/request.h>

#include <filesystem>
#include <string>
#include <unordered_map>

namespace calc {

class JsonRequestParser {
public:
    Request parse_file(const std::filesystem::path& path) const;

private:
    Request parse_json(const std::string& content) const;
    Operation parse_operation(const std::string& op) const;

    const std::unordered_map<std::string, Operation> op_map_{
        { "add", Operation::add },
        { "sub", Operation::sub },
        { "mul", Operation::mul },
        { "div", Operation::div },
        { "pow", Operation::pow },
        { "fact", Operation::fact },
    };
};

} // namespace calc

#endif // CALC_JSON_PARSER_H
