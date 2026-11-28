#pragma once
#include <string>
#include <string_view>

namespace llmt {

// 游戏内提示。
// 约束：
//   1) 可能从工作线程调用 → 一律只入队，不直接碰 UI
//   2) 插件加载阶段 UI 尚未就绪 → 先入队，等 Pump() 在主线程执行
//   3) 去重 + 每局配额，避免刷屏
class Notify {
public:
    static void Init(size_t a_maxPerSession);

    // 任意线程可调用
    static void Show(std::string_view a_text);
    static void Error(std::string_view a_text);

    // 主线程调用：把队列里的消息真正弹出来（kDataLoaded / 每帧钩子里）
    static void Pump();

    static size_t Shown();
    static size_t Pending();
};

} // namespace llmt
