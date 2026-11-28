#include "SKSE/Impl/PCH.h"
#include "Hook.h"

#include <SKSE/SKSE.h>

namespace llmt {

std::string_view Hook::Translate(std::string_view src, CacheStore& store,
                                 Client& client, const Guard& guard)
{
    if (!client.Enabled() || !guard.Translatable(src)) {
        return src;
    }
    auto cache = store.Snapshot();
    if (cache) {
        if (auto hit = cache->Lookup(src); !hit.empty()) {
            return hit;
        }
    }
    client.Submit(std::string(src));   // 异步补译；本次仍显示原文
    return src;
}

void Hook::Install(CacheStore& a_store, Client& a_client, const Guard& a_guard)
{
    // TODO(phase-2): 具体 hook 点
    //   1. BSTranslator::Translate   —— SkyUI / MCM / 菜单文本
    //   2. TESFullName::GetFullName  —— 物品名
    //   3. TESDescription::GetText   —— 书籍 / 说明
    // 用 SKSE::GetTrampoline() + REL::Relocation 安装，回调里调用上面的 Translate()
    SKSE::log::info("[hook] install requested (stub - phase 2)");
}

} // namespace llmt
