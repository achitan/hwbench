#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hwb {

// Minimal JSON DOM used for the spec database. Also accepts // line comments.
class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type() const noexcept { return type_; }
    bool isObject() const noexcept { return type_ == Type::Object; }
    bool isArray() const noexcept { return type_ == Type::Array; }
    bool isString() const noexcept { return type_ == Type::String; }
    bool isNumber() const noexcept { return type_ == Type::Number; }

    bool asBool() const { return bool_; }
    double asNumber() const { return number_; }
    const std::string& asString() const { return string_; }
    const std::vector<JsonValue>& asArray() const { return items_; }  // array items or object values

    const JsonValue* find(std::string_view key) const;
    std::optional<double> getNumber(std::string_view key) const;
    std::optional<std::string> getString(std::string_view key) const;

    // Throws std::runtime_error on malformed input.
    static JsonValue parse(std::string_view text);

private:
    friend class JsonParser;

    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<std::string> keys_;  // object keys, parallel to items_
    std::vector<JsonValue> items_;
};

}  // namespace hwb
