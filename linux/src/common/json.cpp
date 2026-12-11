#include "json.h"

#include <cctype>
#include <cstdlib>

namespace hwbl {

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : s_(text) {}

    JsonValue parseDocument() {
        JsonValue v = parseValue();
        skip();
        if (pos_ != s_.size()) fail("unexpected trailing characters");
        return v;
    }

private:
    [[noreturn]] void fail(const std::string& what) const {
        std::size_t line = 1;
        for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i)
            if (s_[i] == '\n') ++line;
        throw std::runtime_error("JSON line " + std::to_string(line) + ": " + what);
    }

    void skip() {
        for (;;) {
            while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
            if (s_.compare(pos_, 2, "//") == 0) {
                while (pos_ < s_.size() && s_[pos_] != '\n') ++pos_;
            } else if (s_.compare(pos_, 2, "/*") == 0) {
                const auto end = s_.find("*/", pos_ + 2);
                if (end == std::string::npos) fail("unterminated comment");
                pos_ = end + 2;
            } else {
                return;
            }
        }
    }

    char peek() {
        skip();
        return pos_ < s_.size() ? s_[pos_] : '\0';
    }

    void expect(char c) {
        if (peek() != c) fail(std::string("expected '") + c + "'");
        ++pos_;
    }

    JsonValue parseValue() {
        const char c = peek();
        JsonValue v;
        if (c == '{') {
            v.type_ = JsonValue::Type::Object;
            ++pos_;
            if (peek() == '}') {
                ++pos_;
                return v;
            }
            for (;;) {
                if (peek() != '"') fail("expected a key");
                std::string key = parseString();
                expect(':');
                v.members_.emplace_back(std::move(key), parseValue());
                if (peek() == ',') {
                    ++pos_;
                    if (peek() == '}') {  // tolerate a trailing comma
                        ++pos_;
                        return v;
                    }
                    continue;
                }
                expect('}');
                return v;
            }
        }
        if (c == '[') {
            v.type_ = JsonValue::Type::Array;
            ++pos_;
            if (peek() == ']') {
                ++pos_;
                return v;
            }
            for (;;) {
                v.items_.push_back(parseValue());
                if (peek() == ',') {
                    ++pos_;
                    if (peek() == ']') {
                        ++pos_;
                        return v;
                    }
                    continue;
                }
                expect(']');
                return v;
            }
        }
        if (c == '"') {
            v.type_ = JsonValue::Type::String;
            v.string_ = parseString();
            return v;
        }
        if (s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            v.type_ = JsonValue::Type::Bool;
            v.bool_ = true;
            return v;
        }
        if (s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            v.type_ = JsonValue::Type::Bool;
            return v;
        }
        if (s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return v;
        }
        char* end = nullptr;
        const double d = std::strtod(s_.c_str() + pos_, &end);
        if (end == s_.c_str() + pos_) fail("unexpected character");
        pos_ = static_cast<std::size_t>(end - s_.c_str());
        v.type_ = JsonValue::Type::Number;
        v.number_ = d;
        return v;
    }

    std::string parseString() {
        expect('"');
        std::string out;
        while (pos_ < s_.size() && s_[pos_] != '"') {
            char c = s_[pos_++];
            if (c == '\\' && pos_ < s_.size()) {
                const char e = s_[pos_++];
                switch (e) {
                    case 'n': c = '\n'; break;
                    case 't': c = '\t'; break;
                    case 'r': c = '\r'; break;
                    case 'b': c = '\b'; break;
                    case 'f': c = '\f'; break;
                    case 'u': {  // keep ASCII; anything else becomes '?'
                        const long code = std::strtol(s_.substr(pos_, 4).c_str(), nullptr, 16);
                        pos_ += 4;
                        c = code < 128 ? static_cast<char>(code) : '?';
                        break;
                    }
                    default: c = e;
                }
            }
            out += c;
        }
        if (pos_ >= s_.size()) fail("unterminated string");
        ++pos_;
        return out;
    }

    const std::string& s_;
    std::size_t pos_ = 0;
};

JsonValue JsonValue::parse(const std::string& text) { return JsonParser(text).parseDocument(); }

const JsonValue* JsonValue::find(const std::string& key) const {
    for (const auto& m : members_)
        if (m.first == key) return &m.second;
    return nullptr;
}

double JsonValue::numberAt(const std::string& key, double fallback) const {
    const JsonValue* v = find(key);
    return v ? v->number(fallback) : fallback;
}

std::string JsonValue::stringAt(const std::string& key, const std::string& fallback) const {
    const JsonValue* v = find(key);
    return v && v->isString() ? v->string_ : fallback;
}

}  // namespace hwbl
