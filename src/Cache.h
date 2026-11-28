#pragma once
// mmap 翻译缓存：零拷贝查表 + 原子快照发布
#include <cstdint>
#include <string>
#include <string_view>
#include <memory>
#include <atomic>

namespace llmt {

struct Header {
    char     magic[4];        // "SKTR"
    uint16_t version;
    uint8_t  srcLang;
    uint8_t  dstLang;
    uint32_t count;
    uint32_t capacity;        // 2 的幂
    uint32_t blobSize;
    uint32_t blobCapacity;
    uint64_t modelTag;
};
static_assert(sizeof(Header) == 32);

struct IndexEntry {
    uint64_t hash;            // 0 = 空槽, 1 = 墓碑
    uint32_t offset;          // 相对 blob 区
    uint32_t len;             // 原文\0译文\0 的总长
};
static_assert(sizeof(IndexEntry) == 16);

// 只读视图。工作线程生成的译文先落到内存快照，再由主线程替换指针。
class Cache {
public:
    // 从磁盘加载；失败返回 nullptr（调用方降级为"不翻译"）
    static std::shared_ptr<Cache> Load(const std::wstring& path);

    // 命中返回译文（指向 mmap，生命周期随 Cache），否则返回空
    std::string_view Lookup(std::string_view source) const;

    // 仅内存模式（运行时新学到的条目）
    void Insert(std::string_view source, std::string_view translated);

    size_t Size() const noexcept { return count_; }

    Cache() = default;
    ~Cache();
    Cache(const Cache&) = delete;
    Cache& operator=(const Cache&) = delete;

private:
    static uint64_t Hash(std::string_view s) noexcept;   // xxHash64

    const Header*             hdr_  = nullptr;
    const IndexEntry*         idx_  = nullptr;
    const char*               blob_ = nullptr;
    size_t                    mapped_ = 0;
    void*                     file_ = nullptr;

    // 内存增量（运行时新增）
    struct Extra { std::string src, dst; };
    std::unique_ptr<Extra[]>  extra_;
    size_t                    extraCount_ = 0;
    size_t                    count_ = 0;
};

// 原子发布：渲染线程始终读取 snapshot_，写入方构建新对象后 swap
class CacheStore {
public:
    void Publish(std::shared_ptr<const Cache> c) {
        std::atomic_store_explicit(&snapshot_, std::move(c), std::memory_order_release);
    }
    std::shared_ptr<const Cache> Snapshot() const {
        return std::atomic_load_explicit(&snapshot_, std::memory_order_acquire);
    }
private:
    mutable std::shared_ptr<const Cache> snapshot_;
};

} // namespace llmt
