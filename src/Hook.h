#pragma once
#include "Cache.h"
#include "Client.h"
#include "Guard.h"

namespace llmt {

class Hook {
public:
    // 安装 BSTranslator / TESFullName / TESDescription 的钩子
    static void Install(CacheStore& store, Client& client, const Guard& guard);

    // 供钩子内部调用：查缓存，未命中则入队并原样返回
    static std::string_view Translate(std::string_view src, CacheStore& store,
                                      Client& client, const Guard& guard);
};

} // namespace llmt
