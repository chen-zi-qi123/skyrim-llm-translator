#include "SKSE/Impl/PCH.h"
#include "Guard.h"

namespace llmt {

Guard::Guard(const std::string& a_blacklistPath)
{
    if (a_blacklistPath.empty()) {
        return;
    }
    std::ifstream in{ a_blacklistPath };
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty()) {
            blacklist_.insert(line);
        }
    }
}

bool Guard::HasAlpha(std::string_view s)
{
    return std::any_of(s.begin(), s.end(), [](unsigned char c) { return std::isalpha(c) != 0; });
}

int Guard::CountPlaceholders(std::string_view s)
{
    int n = 0;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (s[i] == '%' && (s[i + 1] == 's' || s[i + 1] == 'd' || s[i + 1] == 'f')) {
            ++n;
        } else if (s[i] == '{' && std::isdigit(static_cast<unsigned char>(s[i + 1])) != 0) {
            ++n;
        }
    }
    return n;
}

bool Guard::Translatable(std::string_view s) const
{
    if (s.size() < 4 || s.size() > maxLen_) {
        return false;
    }
    if (blacklist_.contains(std::string(s))) {
        return false;
    }
    // 含真实换行的多是列表预览/长提示，机器翻译意义不大且容易出错
    if (s.find('\n') != std::string_view::npos || s.find('\r') != std::string_view::npos) {
        return false;
    }
    // 必须含空格：排除 AddHeaderOption / SetText / DDS 路径这类标识符
    if (s.find(' ') == std::string_view::npos) {
        return false;
    }
    if (!HasAlpha(s)) {
        return false;
    }
    // 排除翻译系统自己的 $KEY、路径、富文本标记
    for (auto bad : { "$", "/", "\\", "<", ">", ".esp", ".esm", ".pex", ".nif", ".dds" }) {
        if (s.find(bad) != std::string_view::npos) {
            return false;
        }
    }
    return true;
}

bool Guard::VerifyTranslation(std::string_view a_src, std::string_view a_dst) const
{
    if (a_dst.empty() || a_dst.size() > a_src.size() * 4) {
        return false;
    }
    return CountPlaceholders(a_src) == CountPlaceholders(a_dst);
}

} // namespace llmt
