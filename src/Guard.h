#pragma once
// 可翻译性判定：宁可不翻，也不能把标识符翻坏
#include <string>
#include <string_view>
#include <unordered_set>

namespace llmt {

class Guard {
public:
    explicit Guard(const std::string& blacklistPath = {});

    // 返回 true 表示这个字符串可以送去翻译
    bool Translatable(std::string_view s) const;

    // 供工作线程二次校验译文（占位符数量必须一致等）
    bool VerifyTranslation(std::string_view src, std::string_view dst) const;

private:
    static bool HasAlpha(std::string_view s);
    static int  CountPlaceholders(std::string_view s);
    std::unordered_set<std::string> blacklist_;
    size_t maxLen_ = 800;
};

} // namespace llmt
