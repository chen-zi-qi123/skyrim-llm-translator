#include "SKSE/Impl/PCH.h"
#include "Cache.h"

#include <SKSE/SKSE.h>
#include <Windows.h>
#include <cstring>

namespace llmt {

uint64_t Cache::Hash(std::string_view s) noexcept
{
    // FNV-1a 64，与 tools/make_db.py 的 fnv1a64 完全一致
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h > 1 ? h : 2;
}

Cache::~Cache()
{
    if (blob_) {
        ::UnmapViewOfFile(blob_);
    }
    if (file_ && file_ != INVALID_HANDLE_VALUE) {
        ::CloseHandle(static_cast<HANDLE>(file_));
    }
}

std::shared_ptr<Cache> Cache::Load(const std::wstring& a_path)
{
    HANDLE file = ::CreateFileW(a_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        SKSE::log::debug("[cache] cannot open file, err={}", ::GetLastError());
        return nullptr;
    }
    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(file, &size) || size.QuadPart < 32) {
        ::CloseHandle(file);
        return nullptr;
    }
    HANDLE map = ::CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!map) {
        ::CloseHandle(file);
        return nullptr;
    }
    void* view = ::MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
    ::CloseHandle(map);
    if (!view) {
        ::CloseHandle(file);
        return nullptr;
    }

    auto* hdr = static_cast<const Header*>(view);
    const bool ok = std::memcmp(hdr->magic, "SKTR", 4) == 0 && hdr->version == 1 &&
                    hdr->capacity > 0 && (hdr->capacity & (hdr->capacity - 1)) == 0 &&
                    32ull + static_cast<unsigned long long>(hdr->capacity) * sizeof(IndexEntry) <=
                        static_cast<unsigned long long>(size.QuadPart);
    if (!ok) {
        SKSE::log::error("[cache] bad header (magic={:.4} ver={} cap={})",
                         reinterpret_cast<const char*>(hdr->magic), hdr->version, hdr->capacity);
        ::UnmapViewOfFile(view);
        ::CloseHandle(file);
        return nullptr;
    }

    auto c   = std::make_shared<Cache>();
    c->hdr_  = hdr;
    c->idx_  = reinterpret_cast<const IndexEntry*>(static_cast<const char*>(view) + 32);
    c->blob_ = static_cast<const char*>(view) + 32 + static_cast<size_t>(hdr->capacity) * sizeof(IndexEntry);
    c->mapped_ = static_cast<size_t>(size.QuadPart);
    c->count_  = hdr->count;
    c->file_   = file;
    return c;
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
    // TODO: 运行时新增条目写入内存增量（当前版本只读）
}

} // namespace llmt
