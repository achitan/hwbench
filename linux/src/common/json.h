#pragma once
// Minimal JSON reader for specs.json. Accepts // and /* */ comments.

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace hwbl {

class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    static JsonValue parse(const std::string& text);  // throws std::runtime_error

    Type type() const { return type_; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }

    double number(double fallback = 0) const { return type_ == Type::Number ? number_ : fallback; }
    const std::string& string() const { return string_; }
    const std::vector<JsonValue>& items() const { return items_; }

    // Object member, or nullptr.
    const JsonValue* find(const std::string& key) const;
    double numberAt(const std::string& key, double fallback = 0) const;
    std::string stringAt(const std::string& key, const std::string& fallback = {}) const;

private:
    friend class JsonParser;
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0;
    std::string string_;
    std::vector<JsonValue> items_;
    std::vector<std::pair<std::string, JsonValue>> members_;
};

}  // namespace hwbl
