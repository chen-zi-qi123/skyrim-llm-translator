#include "SKSE/Impl/PCH.h"

// 注意顺序：CLSSE 头必须在 Windows.h 之前，
// 否则 MAX_PATH / MEM_RELEASE 等宏会破坏 REX::W32::* 常量。
#include <RE/B/BSScaleformTranslator.h>
#include <SKSE/SKSE.h>

#include "Diagnostics.h"
#include "Notify.h"
#include "Learned.h"
#include "Hook.h"
#include "Util.h"

#include <psapi.h>
#pragma comment(lib, "psapi.lib")

namespace llmt {

namespace {
    using TranslateFn = void (*)(RE::GFxTranslator*, RE::GFxTranslator::TranslateInfo*);

    TranslateFn       g_original = nullptr;
    CacheStore*       g_store    = nullptr;
    Client*           g_client   = nullptr;
    const Guard*      g_guard    = nullptr;
    int               g_logged   = 0;      // 只记录前 40 次，避免刷屏

    // 前置声明：原版 Translate 是成员函数，实际签名在 vtable 里就是 (this, info)
    void HookedTranslate(RE::GFxTranslator* a_this, RE::GFxTranslator::TranslateInfo* a_info)
    {
        // 1) 先让原版跑：$KEY 翻译文件、术语表等照常生效
        g_original(a_this, a_info);
        if (!a_info || !g_store || !g_client || !g_guard) {
            return;
        }
        // 2) 原版已经翻译过的，不动
        if ((static_cast<std::uint8_t>(a_info->flags.underlying()) & 
             static_cast<std::uint8_t>(RE::GFxTranslator::TranslateInfo::Flag::kTranslated)) != 0) {
            return;
        }
        const wchar_t* key = a_info->GetKey();
        if (!key || !*key) {
            return;
        }
        const auto u8 = WideToUtf8(key);
        if (!g_guard->Translatable(u8)) {
            return;
        }
        if (auto cache = g_store->Snapshot(); cache) {
            if (auto hit = cache->Lookup(u8); !hit.empty()) {
                Diagnostics::Hit();
                const auto w = Utf8ToWide(hit);
                if (g_logged < 40) {
                    ++g_logged;
                    SKSE::log::info("[tr] hit \"{}\" -> \"{}\" ({} wchar)", u8, hit, w.size());
                }
                a_info->SetResult(w.c_str());
                return;
            }
        }
        // 上一次运行学到的
        std::string learned;
        if (Learned::Enabled() && Learned::Find(u8, learned)) {
            Diagnostics::Hit();
            const auto w = Utf8ToWide(learned);
            a_info->SetResult(w.c_str());
            return;
        }
        if (g_logged < 40) {
            ++g_logged;
            SKSE::log::info("[tr] miss \"{}\"", u8);
        }
        Diagnostics::Miss(u8, "ui");
        g_client->Submit(u8);   // 未命中：异步补译，本次显示原文
    }

    bool PatchVtable()
    {
        REL::Relocation<std::uintptr_t> vtbl{ RE::BSScaleformTranslator::VTABLE[0] };
        auto** entries = reinterpret_cast<void**>(vtbl.address());
        void*  target  = entries[2];          // GFxTranslator::Translate 的槽位
        if (!target) {
            return false;
        }
        // 合理性校验：目标必须在主模块（SkyrimSE.exe）的地址范围内，
        // 否则说明 vtable 槽位假设错了，宁可不挂钩子也不要乱改内存。
        {
            ::MODULEINFO mi{};
            if (::GetModuleInformation(::GetCurrentProcess(), ::GetModuleHandleW(nullptr), &mi, sizeof(mi))) {
                const auto addr = reinterpret_cast<std::uintptr_t>(target);
                const auto lo   = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
                const auto hi   = lo + mi.SizeOfImage;
                if (addr < lo || addr >= hi) {
                    SKSE::log::error("[hook] vtable[2] (0x{:X}) is outside main module, aborting", addr);
                    return false;
                }
            }
        }
        g_original = reinterpret_cast<TranslateFn>(target);

        DWORD oldProtect = 0;
        if (!::VirtualProtect(&entries[2], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            return false;
        }
        entries[2] = reinterpret_cast<void*>(&HookedTranslate);
        ::VirtualProtect(&entries[2], sizeof(void*), oldProtect, &oldProtect);
        ::FlushInstructionCache(::GetCurrentProcess(), &entries[2], sizeof(void*));
        return true;
    }
}

void Hook::Install(CacheStore& a_store, Client& a_client, const Guard& a_guard)
{
    g_store  = &a_store;
    g_client = &a_client;
    g_guard  = &a_guard;

    if (PatchVtable()) {
        SKSE::log::info("[hook] BSScaleformTranslator::Translate patched (UI / MCM text)");
    } else {
        SKSE::log::error("[hook] failed to patch vtable - UI text will stay untranslated");
    }

    // TODO(phase-3): TESFullName::GetFullName（物品名）/ TESDescription::GetDescription（书籍）
    //   这两个不是 vtable 单点，需按 Address Library ID hook 调用点，
    //   或遍历已加载表单批量替换名称缓存（更稳，见 ROADMAP）。
}

std::string_view Hook::Translate(std::string_view src, CacheStore& store,
                                 Client& client, const Guard& guard)
{
    if (!guard.Translatable(src)) {
        return src;
    }
    if (auto cache = store.Snapshot(); cache) {
        if (auto hit = cache->Lookup(src); !hit.empty()) {
            return hit;
        }
    }
    client.Submit(std::string(src));
    return src;
}

} // namespace llmt
