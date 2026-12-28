#include "Assets.h"
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
static std::string s_root;
static const std::vector<std::string> kImages = { ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".tif", ".tiff" };
static std::string Extension(const fs::path& p) { std::string e = p.extension().u8string(); for (char& c : e) c = (char)tolower((unsigned char)c); return e; }

void Assets::SetRoot(const std::string& f) { s_root = f; }
const std::string& Assets::Root() { return s_root; }
bool Assets::SafeName(const std::string& n) { return !n.empty() && n.find("..") == std::string::npos && n.find(':') == std::string::npos && n[0] != '/' && n[0] != '\\'; }
bool Assets::IsImage(const std::string& p) { return std::find(kImages.begin(), kImages.end(), Extension(fs::u8path(p))) != kImages.end(); }
std::vector<std::string> Assets::List(const std::string& folder, const std::vector<std::string>& extensions, bool keep) {
    std::vector<std::string> r; std::error_code ec; fs::path base = fs::u8path(s_root + "/" + folder);
    auto& want = extensions.empty() ? kImages : extensions;
    for (fs::recursive_directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
        if (std::find(want.begin(), want.end(), Extension(it->path())) == want.end()) continue;
        fs::path p = it->path().lexically_relative(base); if (!keep) p.replace_extension();
        r.push_back(p.generic_u8string());
    }
    std::sort(r.begin(), r.end()); return r;
}
