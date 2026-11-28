#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <atomic>

#include "core/SktrFile.h"

namespace llmt {

using Header     = core::SktrHeader;
using IndexEntry = core::SktrIndex;

// 只读翻译库。实现全部在 core/SktrFile.h（可脱离游戏做单元测试）。
class Cache {
public:
    static std::shared_ptr<Cache> Load(const std::wstring& a_path);

    [[nodiscard]] std::string_view Lookup(std::string_view a_source) const
    {
        return file_ ? file_->Lookup(a_source) : std::string_view{};
    }
    [[nodiscard]] size_t Size() const { return file_ ? file_->Count() : 0; }

private:
    std::unique_ptr<core::SktrFile> file_;
};

// 原子发布：渲染线程读快照，工作线程构建新对象后 swap
class CacheStore {
public:
    void Publish(std::shared_ptr<const Cache> a_cache)
    {
        std::atomic_store_explicit(&snapshot_, std::move(a_cache), std::memory_order_release);
    }
    [[nodiscard]] std::shared_ptr<const Cache> Snapshot() const
    {
        return std::atomic_load_explicit(&snapshot_, std::memory_order_acquire);
    }

private:
    mutable std::shared_ptr<const Cache> snapshot_;
};

} // namespace llmt
