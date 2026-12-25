#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wiistero {

/// Minimal JSON value. dump() is byte-compatible with JavaScript's JSON.stringify
/// for the value types Trystero produces (strings, numbers, booleans, arrays, objects).
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::string, Json>;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool v) : type_(Type::Bool), bool_(v) {}
    Json(int v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(unsigned v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(int64_t v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(uint64_t v) : type_(Type::Number), num_(static_cast<double>(v)) {}
    Json(double v) : type_(Type::Number), num_(v) {}
    Json(const char* v) : type_(Type::String), str_(v) {}
    Json(std::string v) : type_(Type::String), str_(std::move(v)) {}
    Json(std::string_view v) : type_(Type::String), str_(v) {}

    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool fallback = false) const { return isBool() ? bool_ : fallback; }
    double asNumber(double fallback = 0) const { return isNumber() ? num_ : fallback; }
    int64_t asInt(int64_t fallback = 0) const { return isNumber() ? static_cast<int64_t>(num_) : fallback; }
    const std::string& asString() const { return str_; }
    std::string asString(const std::string& fallback) const { return isString() ? str_ : fallback; }

    // Array access
    size_t size() const { return isArray() ? items_.size() : isObject() ? members_.size() : 0; }
    const std::vector<Json>& items() const { return items_; }
    std::vector<Json>& items() { return items_; }
    Json& push(Json v);
    const Json& at(size_t i) const;

    // Object access (insertion ordered)
    const std::vector<Member>& members() const { return members_; }
    const Json* find(std::string_view key) const;
    Json* find(std::string_view key);
    bool has(std::string_view key) const { return find(key) != nullptr; }
    Json& set(std::string key, Json v);
    Json& operator[](std::string_view key);
    /// Returns a shared null value when the key is missing or this is not an object.
    const Json& get(std::string_view key) const;

    /// JSON.stringify-compatible serialization.
    std::string dump() const;
    void dump(std::string& out) const;

    /// Parses JSON text. Rejects nesting deeper than maxDepth.
    static bool parse(std::string_view text, Json& out, std::string* error = nullptr, int maxDepth = 64);

    bool operator==(const Json& other) const;
    bool operator!=(const Json& other) const { return !(*this == other); }

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0;
    std::string str_;
    std::vector<Json> items_;
    std::vector<Member> members_;
};

/// Appends `s` as a JSON string literal using JSON.stringify escaping rules.
void jsonEscapeString(std::string_view s, std::string& out);

} // namespace wiistero
