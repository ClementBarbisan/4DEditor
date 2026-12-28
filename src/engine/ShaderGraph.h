// Shaders built from connected nodes: <assets>/shaders/Name.graph4d. A graph is turned into HLSL and from there on is
// the same as a shader written by hand.
#pragma once
#include "Json.h"
#include "Math4D.h"
#include <string>
#include <vector>

struct GraphPin {
    const char* name; int size;                // number of values; 0: as many as the widest thing connected
    Vec4 value{}; const char* fallback = nullptr;   // HLSL used when nothing is connected; without one the value is edited on the node
};
struct GraphOutput { const char* name; int size; const char* code; };
struct GraphType {
    enum { Material = 1, Fullscreen = 2, Both = 3 };
    enum Kind { Plain, Value, Texture, Plane, Code, Output };
    const char *name, *category, *help; int where; Kind kind;
    std::vector<GraphPin> in; std::vector<GraphOutput> out;
    const char* setup = "";                    // statements that come before the outputs
};
const std::vector<GraphType>& GraphTypes();
const GraphType* FindGraphType(const std::string& name);

struct GraphNode {
    int id = 0; std::string type; float x = 0, y = 0;
    std::vector<Vec4> in;                      // values of unconnected inputs
    Vec4 value{ 1, 1, 1, 1 }; float min = 0, max = 0; bool exposed = false; std::string name, text;   // text: image file or HLSL
    int plane = 0;
};
struct GraphLink { int from = 0, output = 0, to = 0, input = 0; };

struct ShaderGraph {
    bool fullscreen = false; std::vector<GraphNode> nodes; std::vector<GraphLink> links; int nextId = 1;

    static ShaderGraph New(bool fullscreen);   // a small working example
    std::string Save() const;
    bool Load(const std::string& text, std::string& error);
    GraphNode* Find(int id); const GraphNode* Find(int id) const { return const_cast<ShaderGraph*>(this)->Find(id); }
    GraphNode& Add(const std::string& type, float x, float y);
    void Remove(int id);
    const GraphLink* InputOf(int node, int input) const;
    bool Connect(GraphLink l);                 // replaces what was connected there; false if it would make a loop
    bool Reaches(int from, int to) const;      // follows links forward
    // Writes the shader. lineNodes: the node that each line comes from. preview: shows this node's first output instead.
    bool Hlsl(std::string& code, std::vector<int>& lineNodes, std::string& error, int& badNode, int preview = 0) const;
};
