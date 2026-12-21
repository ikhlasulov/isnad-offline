#include "json.h"

#include "util.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace {

const Json &nullJson() {
    static const Json value;
    return value;
}

void appendUtf8(std::string &out, uint32_t cp) {
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

class Parser {
public:
    explicit Parser(const std::string &text) : m_text(text) {}

    bool parseRoot(Json &out) {
        skip();
        if (!parseValue(out, 0)) return false;
        skip();
        if (m_pos != m_text.size()) {
            fail("trailing characters");
            return false;
        }
        return true;
    }

    const std::string &error() const { return m_error; }

private:
    void fail(const char *message) {
        if (m_error.empty()) {
            char buffer[128];
            std::snprintf(buffer, sizeof(buffer), "%s at offset %zu", message,
                          m_pos);
            m_error = buffer;
        }
    }

    void skip() {
        while (m_pos < m_text.size()) {
            char c = m_text[m_pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++m_pos;
            } else {
                break;
            }
        }
    }

    bool literal(const char *text) {
        size_t len = std::strlen(text);
        if (m_text.compare(m_pos, len, text) != 0) return false;
        m_pos += len;
        return true;
    }

    bool parseValue(Json &out, int depth) {
        if (depth > 100) {
            fail("nesting too deep");
            return false;
        }
        skip();
        if (m_pos >= m_text.size()) {
            fail("unexpected end");
            return false;
        }
        char c = m_text[m_pos];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            std::string value;
            if (!parseString(value)) return false;
            out = Json(value);
            return true;
        }
        if (c == 't') {
            if (!literal("true")) {
                fail("invalid literal");
                return false;
            }
            out = Json(true);
            return true;
        }
        if (c == 'f') {
            if (!literal("false")) {
                fail("invalid literal");
                return false;
            }
            out = Json(false);
            return true;
        }
        if (c == 'n') {
            if (!literal("null")) {
                fail("invalid literal");
                return false;
            }
            out = Json(nullptr);
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        fail("unexpected character");
        return false;
    }

    bool parseNumber(Json &out) {
        const char *start = m_text.c_str() + m_pos;
        char *end = nullptr;
        double value = std::strtod(start, &end);
        if (end == start) {
            fail("invalid number");
            return false;
        }
        m_pos += static_cast<size_t>(end - start);
        out = Json(value);
        return true;
    }

    static int hexDigit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    bool parseHex4(uint32_t &value) {
        if (m_pos + 4 > m_text.size()) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            int digit = hexDigit(m_text[m_pos + i]);
            if (digit < 0) return false;
            value = (value << 4) | static_cast<uint32_t>(digit);
        }
        m_pos += 4;
        return true;
    }

    bool parseString(std::string &out) {
        if (m_text[m_pos] != '"') {
            fail("expected string");
            return false;
        }
        ++m_pos;
        out.clear();
        while (m_pos < m_text.size()) {
            unsigned char c = static_cast<unsigned char>(m_text[m_pos++]);
            if (c == '"') return true;
            if (c < 0x20) {
                fail("control character in string");
                return false;
            }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (m_pos >= m_text.size()) {
                fail("unterminated escape");
                return false;
            }
            char esc = m_text[m_pos++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!parseHex4(cp)) {
                    fail("bad unicode escape");
                    return false;
                }
                if (cp >= 0xd800 && cp <= 0xdbff) {
                    if (m_pos + 2 <= m_text.size() && m_text[m_pos] == '\\'
                        && m_text[m_pos + 1] == 'u') {
                        m_pos += 2;
                        uint32_t low = 0;
                        if (!parseHex4(low)) {
                            fail("bad surrogate");
                            return false;
                        }
                        if (low >= 0xdc00 && low <= 0xdfff) {
                            cp = 0x10000 + ((cp - 0xd800) << 10)
                                + (low - 0xdc00);
                        }
                    }
                }
                appendUtf8(out, cp);
                break;
            }
            default:
                fail("bad escape");
                return false;
            }
        }
        fail("unterminated string");
        return false;
    }

    bool parseArray(Json &out, int depth) {
        ++m_pos;
        out = Json::makeArray();
        skip();
        if (m_pos < m_text.size() && m_text[m_pos] == ']') {
            ++m_pos;
            return true;
        }
        while (true) {
            Json value;
            if (!parseValue(value, depth + 1)) return false;
            out.push(value);
            skip();
            if (m_pos >= m_text.size()) {
                fail("unterminated array");
                return false;
            }
            char c = m_text[m_pos++];
            if (c == ']') return true;
            if (c != ',') {
                fail("expected ',' or ']'");
                return false;
            }
        }
    }

    bool parseObject(Json &out, int depth) {
        ++m_pos;
        out = Json::makeObject();
        skip();
        if (m_pos < m_text.size() && m_text[m_pos] == '}') {
            ++m_pos;
            return true;
        }
        while (true) {
            skip();
            if (m_pos >= m_text.size() || m_text[m_pos] != '"') {
                fail("expected object key");
                return false;
            }
            std::string key;
            if (!parseString(key)) return false;
            skip();
            if (m_pos >= m_text.size() || m_text[m_pos] != ':') {
                fail("expected ':'");
                return false;
            }
            ++m_pos;
            Json value;
            if (!parseValue(value, depth + 1)) return false;
            out.set(key, std::move(value));
            skip();
            if (m_pos >= m_text.size()) {
                fail("unterminated object");
                return false;
            }
            char c = m_text[m_pos++];
            if (c == '}') return true;
            if (c != ',') {
                fail("expected ',' or '}'");
                return false;
            }
        }
    }

    const std::string &m_text;
    size_t m_pos = 0;
    std::string m_error;
};

}  // namespace

Json::Json() : m_type(Type::Null) {}
Json::Json(std::nullptr_t) : m_type(Type::Null) {}
Json::Json(bool value) : m_type(Type::Bool), m_bool(value) {}
Json::Json(int value)
    : m_type(Type::Number), m_number(static_cast<double>(value)) {}
Json::Json(int64_t value)
    : m_type(Type::Number), m_number(static_cast<double>(value)) {}
Json::Json(double value) : m_type(Type::Number), m_number(value) {}
Json::Json(const char *value)
    : m_type(Type::String), m_string(value ? value : "") {}
Json::Json(const std::string &value)
    : m_type(Type::String), m_string(value) {}
Json::Json(const std::wstring &value)
    : m_type(Type::String), m_string(utf8(value)) {}

Json Json::makeObject() {
    Json value;
    value.m_type = Type::Object;
    return value;
}

Json Json::makeArray() {
    Json value;
    value.m_type = Type::Array;
    return value;
}

Json Json::parse(const std::string &text, std::string *error) {
    Parser parser(text);
    Json result;
    if (!parser.parseRoot(result)) {
        if (error) *error = parser.error();
        return Json();
    }
    if (error) error->clear();
    return result;
}

bool Json::asBool(bool fallback) const {
    return m_type == Type::Bool ? m_bool : fallback;
}

double Json::asDouble(double fallback) const {
    return m_type == Type::Number ? m_number : fallback;
}

int Json::asInt(int fallback) const {
    return m_type == Type::Number ? static_cast<int>(m_number) : fallback;
}

int64_t Json::asInt64(int64_t fallback) const {
    return m_type == Type::Number ? static_cast<int64_t>(m_number) : fallback;
}

std::string Json::asString(const std::string &fallback) const {
    return m_type == Type::String ? m_string : fallback;
}

const Json::Array &Json::array() const {
    static const Array empty;
    return m_type == Type::Array ? m_array : empty;
}

const Json::Object &Json::object() const {
    static const Object empty;
    return m_type == Type::Object ? m_object : empty;
}

Json::Array &Json::array() {
    if (m_type != Type::Array) {
        m_type = Type::Array;
        m_array.clear();
    }
    return m_array;
}

Json::Object &Json::object() {
    if (m_type != Type::Object) {
        m_type = Type::Object;
        m_object.clear();
    }
    return m_object;
}

bool Json::has(const std::string &key) const {
    return m_type == Type::Object && m_object.find(key) != m_object.end();
}

const Json &Json::get(const std::string &key) const {
    if (m_type != Type::Object) return nullJson();
    auto it = m_object.find(key);
    return it == m_object.end() ? nullJson() : it->second;
}

Json &Json::operator[](const std::string &key) {
    if (m_type != Type::Object) {
        m_type = Type::Object;
        m_object.clear();
    }
    return m_object[key];
}

void Json::set(const std::string &key, Json value) {
    if (m_type != Type::Object) {
        m_type = Type::Object;
        m_object.clear();
    }
    m_object[key] = std::move(value);
}

void Json::push(Json value) {
    if (m_type != Type::Array) {
        m_type = Type::Array;
        m_array.clear();
    }
    m_array.push_back(std::move(value));
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    out.push_back('\n');
    return out;
}

void Json::dumpTo(std::string &out, int indent, int depth) const {
    auto newline = [&](int level) {
        if (indent > 0) {
            out.push_back('\n');
            out.append(static_cast<size_t>(level * indent), ' ');
        }
    };
    switch (m_type) {
    case Type::Null:
        out += "null";
        break;
    case Type::Bool:
        out += m_bool ? "true" : "false";
        break;
    case Type::Number: {
        if (!std::isfinite(m_number)) {
            out += "0";
            break;
        }
        double rounded = std::round(m_number);
        if (std::fabs(m_number - rounded) < 1e-9
            && std::fabs(m_number) < 9.0e15) {
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%.0f", rounded == 0.0 ? 0.0 : rounded);
            out += buffer;
        } else {
            char buffer[64];
            std::snprintf(buffer, sizeof(buffer), "%.12g", m_number);
            out += buffer;
        }
        break;
    }
    case Type::String:
        out.push_back('"');
        for (unsigned char c : m_string) {
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    out += buffer;
                } else {
                    out.push_back(static_cast<char>(c));
                }
            }
        }
        out.push_back('"');
        break;
    case Type::Array: {
        if (m_array.empty()) {
            out += "[]";
            break;
        }
        out.push_back('[');
        for (size_t i = 0; i < m_array.size(); ++i) {
            if (i) out.push_back(',');
            newline(depth + 1);
            m_array[i].dumpTo(out, indent, depth + 1);
        }
        newline(depth);
        out.push_back(']');
        break;
    }
    case Type::Object: {
        if (m_object.empty()) {
            out += "{}";
            break;
        }
        out.push_back('{');
        bool first = true;
        for (const auto &item : m_object) {
            if (!first) out.push_back(',');
            first = false;
            newline(depth + 1);
            out.push_back('"');
            for (unsigned char c : item.first) {
                if (c == '"' || c == '\\') out.push_back('\\');
                if (c == '\n') {
                    out += "\\n";
                } else if (c == '\r') {
                    out += "\\r";
                } else if (c == '\t') {
                    out += "\\t";
                } else if (c < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    out += buffer;
                } else {
                    out.push_back(static_cast<char>(c));
                }
            }
            out += "\":";
            if (indent > 0) out.push_back(' ');
            item.second.dumpTo(out, indent, depth + 1);
        }
        newline(depth);
        out.push_back('}');
        break;
    }
    }
}
