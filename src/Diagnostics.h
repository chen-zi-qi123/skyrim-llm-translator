#pragma once
#include <string>
#include <string_view>

namespace llmt {

// 记录"运行时遇到、但库里没有"的字符串，供使用者补齐自己的翻译库。
// 输出格式：TSV，可直接被 tools/make_db.py 消费（src<TAB>dst 时留空 dst）。
class Diagnostics {
public:
    static void Init(const std::wstring& a_path, size_t a_maxEntries);
    static void Miss(std::string_view a_text, const char* a_source);
    static void Hit();
    static void Flush();
    static void Stats(size_t& a_hit, size_t& a_miss);
};

} // namespace llmt
