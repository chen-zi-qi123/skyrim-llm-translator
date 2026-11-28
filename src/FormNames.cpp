#include "SKSE/Impl/PCH.h"

// CLSSE 头必须在 Windows.h 之前
#include <RE/T/TESDataHandler.h>
#include <RE/T/TESFullName.h>
#include <RE/T/TESObjectARMO.h>
#include <RE/T/TESObjectWEAP.h>
#include <RE/T/TESObjectBOOK.h>
#include <RE/T/TESObjectMISC.h>
#include <RE/T/TESObjectCONT.h>
#include <RE/T/TESObjectACTI.h>
#include <RE/T/TESObjectLIGH.h>
#include <RE/T/TESAmmo.h>
#include <RE/A/AlchemyItem.h>
#include <RE/I/IngredientItem.h>
#include <RE/S/SpellItem.h>
#include <RE/T/TESObjectCELL.h>
#include <RE/T/TESWorldSpace.h>
#include <SKSE/SKSE.h>

#include "Diagnostics.h"
#include "FormNames.h"
#include "Guard.h"

namespace llmt {

namespace {
    size_t g_lastCount = 0;
    const Guard* g_guard = nullptr;

    template <class Fn>
    void ForEachName(RE::TESForm* a_form, Fn&& a_fn)
    {
        // 各物品类都继承 TESFullName，静态转换是安全的（同一次继承链）
        if (auto* fullName = static_cast<RE::TESFullName*>(a_form); fullName) {
            a_fn(*fullName);
        }
    }

    template <class T>
    void TranslateArray(RE::TESDataHandler* a_dh, CacheStore& a_store, size_t& a_count)
    {
        auto& arr = a_dh->GetFormArray<T>();
        auto cache = a_store.Snapshot();
        if (!cache) {
            return;
        }
        for (auto* form : arr) {
            if (!form) {
                continue;
            }
            auto* fullName = static_cast<RE::TESFullName*>(form);
            const char* name = fullName->GetFullName();
            if (!name || !*name) {
                continue;
            }
            const std::string_view src{ name };
            if (g_guard && !g_guard->Translatable(src)) {
                continue;
            }
            if (auto hit = cache->Lookup(src); !hit.empty()) {
                const std::string dst{ hit };
                fullName->SetFullName(dst.c_str());
                ++a_count;
                Diagnostics::Hit();
            } else {
                Diagnostics::Miss(src, "form");
            }
        }
    }
}

size_t FormNames::LastCount() { return g_lastCount; }

void FormNames::TranslateAll(CacheStore& a_store, const Guard& a_guard)
{
    g_guard = &a_guard;
    auto* dh = RE::TESDataHandler::GetSingleton();
    if (!dh) {
        SKSE::log::warn("[formnames] TESDataHandler not ready");
        return;
    }
    size_t count = 0;
    TranslateArray<RE::TESObjectARMO>(dh, a_store, count);
    TranslateArray<RE::TESObjectWEAP>(dh, a_store, count);
    TranslateArray<RE::TESObjectBOOK>(dh, a_store, count);
    TranslateArray<RE::TESObjectMISC>(dh, a_store, count);
    TranslateArray<RE::TESObjectCONT>(dh, a_store, count);
    TranslateArray<RE::TESObjectACTI>(dh, a_store, count);   // 含 flora / furniture
    TranslateArray<RE::TESObjectLIGH>(dh, a_store, count);
    TranslateArray<RE::TESAmmo>(dh, a_store, count);
    TranslateArray<RE::AlchemyItem>(dh, a_store, count);
    TranslateArray<RE::IngredientItem>(dh, a_store, count);
    TranslateArray<RE::SpellItem>(dh, a_store, count);
    TranslateArray<RE::TESObjectCELL>(dh, a_store, count);
    TranslateArray<RE::TESWorldSpace>(dh, a_store, count);

    g_lastCount = count;
    SKSE::log::info("[formnames] renamed {} forms", count);
}

} // namespace llmt
