// Minimal JSON value, used for scenes, prefabs and undo snapshots.
#pragma once
#include <string>
#include <utility>
#include <vector>
#ifndef _WIN32
#include <strings.h>
#define _stricmp strcasecmp
#endif

struct Json {
    enum Type { Null, Bool, Number, String, Array, Object };
    Type type = Null;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    Json() = default;
    Json(double n) : type(Number), num(n) {}
    Json(float n) : type(Number), num(n) {}
    Json(int n) : type(Number), num(n) {}
    Json(bool b) : type(Bool), num(b) {}
    Json(const std::string& s) : type(String), str(s) {}
    Json(const char* s) : type(String), str(s) {}
    static Json MakeArray() { Json j; j.type = Array; return j; }
    static Json MakeObject() { Json j; j.type = Object; return j; }

    void Set(const std::string& key, Json v) { type = Object; obj.emplace_back(key, std::move(v)); }
    const Json* Find(const char* key) const { for (auto& kv : obj) if (kv.first == key) return &kv.second; return nullptr; }
    float FloatOr(float d) const { return type == Number ? (float)num : d; }
    bool BoolOr(bool d) const { return type == Bool ? num != 0 : d; }
    std::string StringOr(const char* d) const { return type == String ? str : d; }

    std::string Dump() const;
    static bool Parse(const std::string& text, Json& out, std::string& error);
};
