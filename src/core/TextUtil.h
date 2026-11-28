#pragma once
// 纯逻辑工具，无平台依赖，便于单元测试
#include <string>
#include <string_view>

namespace llmt::core {

// 全 ASCII？用于判断"是否已经是译文/非英文"。
// 本地化插件的名称会解析成非 ASCII（如「铁剑」），对它做内存改名是危险的，
// 因此只处理纯 ASCII 的原文。
inline bool IsAscii(std::string_view s)
{
    for (unsigned char c : s) {
        if (c >= 0x80) return false;
    }
    return true;
}

// 去掉首尾空白
inline std::string_view TrimView(std::string_view s)
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

} // namespace llmt::core
