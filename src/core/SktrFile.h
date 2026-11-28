#pragma once
// .sktr 只读映射 + 查表。无 SKSE 依赖，便于单元测试。
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <Windows.h>

namespace llmt::core {

struct SktrHeader {
    char     magic[4];
    uint16_t version;
    uint8_t  srcLang;
    uint8_t  dstLang;
    uint32_t count;
    uint32_t capacity;
    uint32_t blobSize;
    uint32_t blobCapacity;
    uint64_t modelTag;
};
static_assert(sizeof(SktrHeader) == 32);

struct SktrIndex {
    uint64_t hash;
    uint32_t offset;
    uint32_t len;
};
static_assert(sizeof(SktrIndex) == 16);

// 与 tools/make_db.py 的 fnv1a64 完全一致
inline uint64_t Fnv1a64(std::string_view s)
{
    uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h > 1 ? h : 2;
}

class SktrFile {
public:
    SktrFile() = default;
    ~SktrFile() { Close(); }
    SktrFile(const SktrFile&) = delete;
    SktrFile& operator=(const SktrFile&) = delete;

    bool Open(const std::wstring& a_path)
    {
        Close();
        file_ = ::CreateFileW(a_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) { file_ = nullptr; return false; }
        LARGE_INTEGER sz{};
        if (!::GetFileSizeEx(file_, &sz) || sz.QuadPart < 32) { Close(); return false; }
        map_ = ::CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!map_) { Close(); return false; }
        view_ = ::MapViewOfFile(map_, FILE_MAP_READ, 0, 0, 0);
        ::CloseHandle(map_); map_ = nullptr;
        if (!view_) { Close(); return false; }
        size_ = static_cast<size_t>(sz.QuadPart);

        hdr_ = static_cast<const SktrHeader*>(view_);
        const bool ok = std::memcmp(hdr_->magic, "SKTR", 4) == 0 && hdr_->version == 1 &&
                        hdr_->capacity > 1 && (hdr_->capacity & (hdr_->capacity - 1)) == 0 &&
                        32ull + static_cast<unsigned long long>(hdr_->capacity) * sizeof(SktrIndex) <= size_;
        if (!ok) { Close(); return false; }
        idx_  = reinterpret_cast<const SktrIndex*>(static_cast<const char*>(view_) + 32);
        blob_ = static_cast<const char*>(view_) + 32 + static_cast<size_t>(hdr_->capacity) * sizeof(SktrIndex);
        return true;
    }

    void Close()
    {
        if (view_) { ::UnmapViewOfFile(view_); view_ = nullptr; }
        if (map_) { ::CloseHandle(map_); map_ = nullptr; }
        if (file_) { ::CloseHandle(file_); file_ = nullptr; }
        hdr_ = nullptr; idx_ = nullptr; blob_ = nullptr; size_ = 0;
    }

    [[nodiscard]] bool   Ok() const { return hdr_ != nullptr; }
    [[nodiscard]] size_t Count() const { return hdr_ ? hdr_->count : 0; }
    [[nodiscard]] size_t Capacity() const { return hdr_ ? hdr_->capacity : 0; }

    // 命中返回译文（指向映射内存），否则空
    [[nodiscard]] std::string_view Lookup(std::string_view a_src) const
    {
        if (!hdr_) return {};
        const auto mask = static_cast<uint64_t>(hdr_->capacity) - 1;
        auto i = Fnv1a64(a_src) & mask;
        for (uint32_t probe = 0; probe < hdr_->capacity; ++probe) {
            const auto& e = idx_[i];
            if (e.hash == 0) return {};
            if (e.hash != 1) {
                const char* rec = blob_ + e.offset;
                std::string_view src{ rec };
                if (src == a_src) return std::string_view{ rec + src.size() + 1 };
            }
            i = (i + 1) & mask;
        }
        return {};
    }

private:
    HANDLE             file_{ nullptr };
    HANDLE             map_{ nullptr };
    void*              view_{ nullptr };
    size_t             size_{ 0 };
    const SktrHeader*  hdr_{ nullptr };
    const SktrIndex*   idx_{ nullptr };
    const char*        blob_{ nullptr };
};

} // namespace llmt::core
