// The reference of all components, fields and script functions, as Markdown.
#pragma once
#include <string>
#include <vector>

namespace Reference {
std::string Text();
std::string Meaning(const std::string& type, const std::string& field);        // what the reference says about a field, or about the component if it is empty
std::vector<std::string> Missing();            // what has no explanation yet, or an explanation without anything it belongs to
}
