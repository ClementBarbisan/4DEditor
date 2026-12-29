// The tree of nodes that an FBX file consists of, in its binary or its text form. What the nodes mean is up to ModelImport.cpp.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct FbxNode {
    struct Value { double num = 0; int64_t whole = 0; std::string text; std::vector<double> list; };
    std::string name; std::vector<Value> values; std::vector<FbxNode> kids;

    const FbxNode* Find(const char* n) const { for (auto& k : kids) if (k.name == n) return &k; return nullptr; }
    const std::vector<double>& List(const char* n) const;                        // the numbers of a node below this one; empty if there is none
    std::string Text(size_t i) const { return i < values.size() ? values[i].text : std::string(); }
    int64_t Whole(size_t i) const { return i < values.size() ? values[i].whole : 0; }
    std::string Label() const;                                                   // the name that an object was given: its second value
};
bool ReadFbxFile(const std::string& data, FbxNode& root, int& version, std::string& error);
