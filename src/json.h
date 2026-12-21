#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;

    Json();
    Json(std::nullptr_t);
    Json(bool value);
    Json(int value);
    Json(int64_t value);
    Json(double value);
    Json(const char *value);
    Json(const std::string &value);
    Json(const std::wstring &value);

    static Json makeObject();
    static Json makeArray();
    static Json parse(const std::string &text, std::string *error = nullptr);

    Type type() const { return m_type; }
    bool isNull() const { return m_type == Type::Null; }
    bool isBool() const { return m_type == Type::Bool; }
    bool isNumber() const { return m_type == Type::Number; }
    bool isString() const { return m_type == Type::String; }
    bool isArray() const { return m_type == Type::Array; }
    bool isObject() const { return m_type == Type::Object; }

    bool asBool(bool fallback = false) const;
    double asDouble(double fallback = 0.0) const;
    int asInt(int fallback = 0) const;
    int64_t asInt64(int64_t fallback = 0) const;
    std::string asString(const std::string &fallback = {}) const;
    const Array &array() const;
    const Object &object() const;
    Array &array();
    Object &object();

    bool has(const std::string &key) const;
    const Json &get(const std::string &key) const;
    Json &operator[](const std::string &key);
    void set(const std::string &key, Json value);
    void push(Json value);

    std::string dump(int indent = 2) const;

private:
    void dumpTo(std::string &out, int indent, int depth) const;

    Type m_type = Type::Null;
    bool m_bool = false;
    double m_number = 0.0;
    std::string m_string;
    Array m_array;
    Object m_object;
};
