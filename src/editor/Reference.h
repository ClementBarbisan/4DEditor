// The reference of all components, fields and script functions, as Markdown.
#pragma once
#include <string>
#include <vector>

namespace Reference {
std::string Text();
std::vector<std::string> Missing();            // what has no explanation yet, or an explanation without anything it belongs to
}
