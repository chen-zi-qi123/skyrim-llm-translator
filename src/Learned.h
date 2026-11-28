#pragma once
#include <string>
#include <string_view>

namespace llmt {

// 运行时学到的译文（异步补译的结果）。
// 存独立增量文件（TSV，一行一条），启动时加载，退出/存档时落盘。
// 与只读的 .sktr 主库分离：主库由使用者用 tools/make_db.py 维护，
// 增量文件是"这次运行新学到的"，可以随时删掉或合并进主库。
class Learned {
public:
    static void Init(const std::wstring& a_path, size_t a_maxPerSession, bool a_enabled);
    static void Load();

    // 命中返回译文的副本指针（生命周期到下次写入为止，调用方应立即使用）
    static bool Find(std::string_view a_src, std::string& a_out);

    static void Add(std::string_view a_src, std::string_view a_dst);
    static void Flush();
    static size_t Count();
    static bool Enabled();
};

} // namespace llmt
