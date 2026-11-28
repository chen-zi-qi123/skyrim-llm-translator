#pragma once
#include "Cache.h"
#include "Guard.h"

namespace llmt {

// 不挂钩子：直接改写内存里各表单的 TESFullName。
// 优点：零 hook、零冲突、对任何 mod 透明。
// 调用时机：数据加载完成 / 读档 / 新游戏之后。
class FormNames {
public:
    static void TranslateAll(CacheStore& a_store, const Guard& a_guard);

    // 返回本次改写的条目数（仅用于日志）
    static size_t LastCount();
};

} // namespace llmt
