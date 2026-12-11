#include "hwb/core/json.h"

#include <charconv>
#include <format>
#include <stdexcept>

namespace hwb {

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : s_(text) {}

    JsonValue parseDocument() {
        JsonValue v = parseValue();
        skipWhitespace();
        if (pos_ != s_.size()) fail("unexpected trailing characters");
        return v;
    }

private:
    std::string_view s_;
    std::size_t pos_ = 0;

    [[noreturn]] void fail(std::string_view message) const {
        std::size_t line = 1;
        for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i)
            if (s_[i] == '\n') ++line;
        throw std::runtime_error(std::format("JSON error at line {}: {}", line, message));
    }

    bool atEnd() const { return pos_ >= s_.size(); }
    char peek() const { return atEnd() ? '\0' : s_[pos_]; }

    void skipWhitespace() {
        while (!atEnd()) {
            char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else if (c == '/' && pos_ + 1 < s_.size() && s_[pos_ + 1] == '/') {
                while (!atEnd() && s_[pos_] != '\n') ++pos_;
            } else {
                break;
            }
        }
    }

    void expect(char c) {
        skipWhitespace();
        if (peek() != c) fail(std::format("expected '{}'", c));
        ++pos_;
    }

    JsonValue parseValue() {
        skipWhitespace();
        if (atEnd()) fail("unexpected end of input");
        char c = peek();
        if (c == '{') return parseObject();
        if (c == '[') return parseArray();
        if (c == '"') {
            JsonValue v;
            v.type_ = JsonValue::Type::String;
            v.string_ = parseString();
            return v;
        }
        if (c == 't' || c == 'f' || c == 'n') return parseLiteral();
        return parseNumber();
    }

    JsonValue parseObject() {
        JsonValue v;
        v.type_ = JsonValue::Type::Object;
        expect('{');
        skipWhitespace();
        if (peek() == '}') {
            ++pos_;
            return v;
        }
        for (;;) {
            skipWhitespace();
            if (peek() != '"') fail("expected object key");
            v.keys_.push_back(parseString());
            expect(':');
            v.items_.push_back(parseValue());
            skipWhitespace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == '}') {
                ++pos_;
                return v;
            }
            fail("expected ',' or '}'");
        }
    }

    JsonValue parseArray() {
        JsonValue v;
        v.type_ = JsonValue::Type::Array;
        expect('[');
        skipWhitespace();
        if (peek() == ']') {
            ++pos_;
            return v;
        }
        for (;;) {
            v.items_.push_back(parseValue());
            skipWhitespace();
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == ']') {
                ++pos_;
                return v;
            }
            fail("expected ',' or ']'");
        }
    }

    static void appendUtf8(std::string& out, unsigned cp) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    unsigned parseHex4() {
        if (pos_ + 4 > s_.size()) fail("truncated \\u escape");
        unsigned value = 0;
        auto [ptr, ec] = std::from_chars(s_.data() + pos_, s_.data() + pos_ + 4, value, 16);
        if (ec != std::errc{} || ptr != s_.data() + pos_ + 4) fail("invalid \\u escape");
        pos_ += 4;
        return value;
    }

    std::string parseString() {
        std::string out;
        ++pos_;  // opening quote
        while (!atEnd()) {
            char c = s_[pos_++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (atEnd()) break;
            char e = s_[pos_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = parseHex4();
                    if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 6 <= s_.size() && s_[pos_] == '\\' &&
                        s_[pos_ + 1] == 'u') {
                        pos_ += 2;
                        unsigned lo = parseHex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: fail("invalid escape sequence");
            }
        }
        fail("unterminated string");
    }

    JsonValue parseLiteral() {
        JsonValue v;
        auto match = [&](std::string_view word) {
            if (s_.substr(pos_, word.size()) == word) {
                pos_ += word.size();
                return true;
            }
            return false;
        };
        if (match("true")) {
            v.type_ = JsonValue::Type::Bool;
            v.bool_ = true;
        } else if (match("false")) {
            v.type_ = JsonValue::Type::Bool;
        } else if (match("null")) {
            v.type_ = JsonValue::Type::Null;
        } else {
            fail("invalid literal");
        }
        return v;
    }

    JsonValue parseNumber() {
        std::size_t start = pos_;
        while (!atEnd()) {
            char c = s_[pos_];
            if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E')
                ++pos_;
            else
                break;
        }
        if (start == pos_) fail("unexpected character");
        JsonValue v;
        v.type_ = JsonValue::Type::Number;
        auto [ptr, ec] = std::from_chars(s_.data() + start, s_.data() + pos_, v.number_);
        if (ec != std::errc{} || ptr != s_.data() + pos_) fail("invalid number");
        return v;
    }
};

const JsonValue* JsonValue::find(std::string_view key) const {
    if (type_ != Type::Object) return nullptr;
    for (std::size_t i = 0; i < keys_.size(); ++i)
        if (keys_[i] == key) return &items_[i];
    return nullptr;
}

std::optional<double> JsonValue::getNumber(std::string_view key) const {
    const JsonValue* v = find(key);
    if (v && v->isNumber()) return v->asNumber();
    return std::nullopt;
}

std::optional<std::string> JsonValue::getString(std::string_view key) const {
    const JsonValue* v = find(key);
    if (v && v->isString()) return v->asString();
    return std::nullopt;
}

JsonValue JsonValue::parse(std::string_view text) {
    // Skip a UTF-8 BOM if present.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        text.remove_prefix(3);
    return JsonParser(text).parseDocument();
}

}  // namespace hwb
