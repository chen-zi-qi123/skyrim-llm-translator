#include "SKSE/Impl/PCH.h"

#include <SKSE/SKSE.h>

#include "Cache.h"

namespace llmt {

std::shared_ptr<Cache> Cache::Load(const std::wstring& a_path)
{
    auto file = std::make_unique<core::SktrFile>();
    if (!file->Open(a_path)) {
        SKSE::log::warn("[cache] open failed: {}",
                        std::string(a_path.begin(), a_path.end()));
        return nullptr;
    }
    auto c    = std::make_shared<Cache>();
    c->file_  = std::move(file);
    SKSE::log::info("[cache] opened {}, {} entries", 
                    std::string(a_path.begin(), a_path.end()), c->Size());
    return c;
}

} // namespace llmt
