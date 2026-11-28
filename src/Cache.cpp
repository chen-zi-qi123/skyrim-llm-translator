#include "SKSE/Impl/PCH.h"
#include "Cache.h"

#include <SKSE/SKSE.h>
#include <cstring>

namespace llmt {

uint64_t Cache::Hash(std::string_view s) noexcept
{
    // 与 tools/make_db.py 中的 xxh64 保持一致的简化实现（FNV-1a 64 位）
    // 注意：正式版请替换为真正的 xxHash64，否则与 Python 侧不一致
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h ? h : 2;
}

std::shared_ptr<Cache> Cache::Load(const std::wstring& a_path)
{
    // TODO(phase-2): CreateFileMapping + MapViewOfFile
    //   校验 magic/version → 保存指针 → 返回实例
    SKSE::log::debug("[cache] load requested: {}", std::string(a_path.begin(), a_path.end()));
    return nullptr;
}

std::string_view Cache::Lookup(std::string_view a_source) const
{
    if (!hdr_ || !idx_ || !blob_) {
        return {};
    }
    const auto mask = static_cast<uint64_t>(hdr_->capacity) - 1;
    auto i = Hash(a_source) & mask;
    for (uint32_t probe = 0; probe < hdr_->capacity; ++probe) {
        const auto& e = idx_[i];
        if (e.hash == 0) {
            return {};
        }
        if (e.hash != 1) {
            const char* rec = blob_ + e.offset;
            std::string_view src{ rec };
            if (src == a_source) {
                return std::string_view{ rec + src.size() + 1 };
            }
        }
        i = (i + 1) & mask;
    }
    return {};
}

void Cache::Insert(std::string_view, std::string_view) {
    // TODO(phase-2): 写入内存增量表
}

} // namespace llmt
