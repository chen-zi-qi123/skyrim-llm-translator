# 架构与设计决策

记录为什么这么设计，以及**哪些坑是踩过才知道的**。

---

## 1. 为什么记录级文本不该自己改内存

最初的做法是：遍历 `TESDataHandler` 的表单数组，把英文名替换成中文。

```cpp
const char* name = fullName->GetFullName();   // "Black Leather Harness"
fullName->SetFullName("黑色皮革束身带");
```

局部可行，但有三个硬伤：

### ① 本地化插件存的是字符串 ID，不是指针

`TESFullName` 的成员是 `BSFixedString fullName`。对**非本地化**插件，它是指向插件文件内
字符串的指针；对**本地化**插件（`Skyrim.esm`、`Dawnguard.esm`、多数官方 CC），
它存的是一个 4 字节的**字符串 ID**，`GetFullName()` 由引擎查字符串表解析。

在这种情况下调用 `SetFullName`，等于把指针写进 ID 字段——存档序列化时会读到垃圾。

> 实测表现：原版物品（开锁器、铁剑）在中文整合包里本来就是中文，说明它们走的正是
> 本地化路径。要绕过就得加一堆「是不是 ASCII」「是不是主文件」的判断，越补越脆。

### ② 按字符串匹配会串味

`"Iron Clamps (Nipples)"` 和别的记录里同名串会被当成同一条；
反过来，同一记录里 `FULL` 和 `DESC` 的同名文本也无法区分。

### ③ 社区已有标准实现

中文模组圈用 **Dynamic String Distributor (DSD)** 做记录级文本替换，按

```
form_id  = "05000802|ccafdsse001-dwesanctuary.esm"
type     = "ARMO FULL" / "NPC_ FULL" / "RACE DESC" / "MESG ITXT" / "GMST DATA"
```

精确定位到「哪个插件的哪条记录的哪个子记录」。一个整合包里就有 78 个配置文件、8171 条，
覆盖 `NPC_ FULL`(3241)、`CELL FULL`(1094)、`LCTN FULL`(852)、`BPTD BPTN`(53) 等。

**结论：记录级交给 DSD，我们只负责生成它的 JSON。**

---

## 2. 子记录签名有歧义（导致过一次真崩溃）

```
RNAM  INFO  → 对话文本
      NPC_  → 种族 FormID（4 字节二进制）
NNAM  MESG  → 按钮文本
      其它  → 多为二进制
```

早期提取器只判断子记录签名，不看所属记录类型，于是：

```
NPC 0x0A4BA5（SD+ 的强盗掠夺者）
  RNAM 原值 47 37 01 00  →  0x00013747 OrcRace ✓
  被翻成   25 73 00      →  无效种族，指针解析为 0
```

游戏生成该 NPC 时在 `SkyrimSE.exe+03BB50A` 解引用空指针崩溃。

修复：提取与写回都按 `(记录类型, 子记录)` 白名单。

```python
TEXT_SUBS = {
    b"FULL": None,                    # 绝大多数记录的 FULL 都是名字
    b"DESC": {b"BOOK", b"MESG", b"RACE", ...},
    b"ITXT": {b"MESG"},
    b"NNAM": {b"MESG"},
    b"RNAM": {b"INFO"},               # 只翻对话，绝不碰种族
}
```

修复后全库审计 122 个已汉化插件：二进制字段与原始零差异。

---

## 3. 界面文本为什么要钩子

`BSScaleformTranslator::Translate` 是 SkyUI / MCM / 菜单文本的统一入口：

```cpp
void HookedTranslate(RE::GFxTranslator* a_this, TranslateInfo* a_info)
{
    original(a_this, a_info);        // ① 先让原版处理 $KEY 翻译文件
    if (已翻译) return;               // ② 原版翻过了就不动
    if (!guard.Translatable(key)) return;
    if (命中 .sktr) a_info->SetResult(译文);
    else client.Submit(key);          // ③ 未命中 → 异步补译
}
```

**先调原版**是关键：这样和任何现有的 `Interface\Translations` 汉化都不冲突，
我们只补原版没翻的部分。

---

## 4. 异步补译的时机

```
渲染线程：查表 → 未命中 → 入队 + 返回原文（只做查表和入队，不等网络）

实测单次请求耗时（同一台机器、同一条 UI 文本）：
  本地 llama.cpp Qwen3-8B   约 0.1 ~ 0.6 s
  云端 deepseek 类模型      约 2 ~ 4 s
工作线程：出队 → POST → 结果写 learned.tsv + 内存表
下次打开菜单：命中内存表，直接显示中文
```

`Translate` 在菜单打开期间每帧都被调用，所以内存表更新后**同一帧或下一帧**就能显示，
不需要重启。真正需要重启的只有磁盘部分（`learned.tsv` 在启动时加载）。

---

## 5. 配置解析的两个坑

### `GetPrivateProfileIntW` 不认 `true`

```c
GetPrivateProfileIntW(L"General", L"Enabled", ...)   // "true" → 0
```

配置文件写着 `Enabled = true`，读出来是 0，插件静默不工作。
现在布尔值一律按字符串读，再自己判断 `true/1/yes/on`。

### 相对路径的基准不是游戏根目录

ini 里写 `SKSE\Plugins\LLMTranslator\translations.sktr`，直接传给 `CreateFileW`
会相对**游戏根目录**解析，而文件在 `Data\` 下。现在所有 ini 路径统一走
`ResolveDataPath()`：相对路径补 `Data\` 前缀，绝对路径原样。

这两条都有单元测试（`tests/selftest.cpp` 第 1、2 组）。

---

## 6. 为什么静态链接

第一版动态链接 `spdlog.dll` / `fmt.dll`，结果：

```
plugin LLMTranslator.dll (00000000 00000000) no version data 0 (handle 0)
```

`handle 0` = `LoadLibrary` 失败。而且即使依赖齐全，多个 mod 带不同版本的
`spdlog.dll` 也会互相覆盖。

现在用 `x64-windows-static` + 静态 CRT，依赖只剩系统 DLL
（`WINHTTP` `KERNEL32` `ole32` `VERSION` `USER32` `SHELL32`）。

---

## 7. SKSE 插件必须有版本信息

```
plugin LLMTranslator.dll (00000000 00000000) no version data 0 (handle 0)
```

同一个 `handle 0`，另一个原因：**没有导出 `SKSEPlugin_Version`**。
SKSE 2.2+ 在 `SKSEPlugin_Load` 之前会读取插件声明的兼容版本，读不到就直接拒绝加载，
连日志文件都不会创建。

CommonLibSSE-NG 用宏解决：

```cpp
SKSEPluginInfo(
    .Version = { 1, 0, 0, 0 },
    .Name = "LLMTranslator",
    .Author = "...",
    .RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary);
```

---

## 8. 头文件顺序：CLSSE 必须先于 Windows.h

`<Windows.h>` 定义了 `MAX_PATH`（260）、`MEM_RELEASE`（0x8000）等宏，
会把 CLSSE 的 `REX::W32::MAX_PATH` 展开成 `REX::W32::260`，报
`C2589: "常数": "::" 右边的非法标记`。

约定：

```cpp
#include "SKSE/Impl/PCH.h"
#include <RE/B/BSScaleformTranslator.h>   // CLSSE 先
#include <SKSE/SKSE.h>
#include "Util.h"                          // 内含 <Windows.h>，放最后
```

另外要全局定义 `NOMINMAX` / `WIN32_LEAN_AND_MEAN`，否则 `min`/`max` 宏会撞 `std::min`。

---

## 9. 线程与 UI

`RE::DebugNotification` 只能在主线程调用。工作线程的失败通知、插件加载阶段的配置错误
都不能直接弹——所以 `Notify` 只做入队，由主线程的 `Pump()`（消息回调 + 每帧钩子）统一播。

同时有去重与配额（同一条一次、每局最多 10 条），避免刷屏。

---

## 10. 数据质量比代码更容易出问题

实测中发现的坏数据：

```
"Iron Clamps (Nipples)"    → "铁制口塞（梨形）"        误译（clamps=夹具）
"Rusty Iron Chain Harness" → "锈铁锁身带\n1. 羞耻面具..." 长描述错配到短名字
"White Leather Armbinder"  → "白色皮革臂缚\n"            \n 转义未还原
```

原因：批量翻译时按编号回填，模型一旦多行输出，编号就会错位。

现在的校验规则（`tools/translate_worklist.py` 的 `ok()`）：

```
译文必须含中文
中文字数 × 2 ≥ 英文字母数（允许 Skyrim / SexLab 这类专有名词）
译文残留 \n 字面量 → 丢弃
译文含 1. 2. 列表特征 → 丢弃
原文 ≤ 40 字节时：译文长度不得超过原文 2.5 倍 + 8
与原文完全相同（照抄英文）→ 丢弃
```

其中「不得出现小写英文单词」这条过严的规则已经去掉：它把
「检测到 Skyrim VR 时显示。」这类完全正确的译文也毙掉了。
改为判断**中文占比**，专有名词可以保留。

批处理还有一条更关键的前置约束：**返回行数必须与条目数完全相等**
才按顺序对齐，否则整批作废改单条重试。少一行就会让后面每条译文
落到下一条原文上——上面「长描述塞进物品名」就是这么产生的。

这些规则目前只有 Python 侧实现，还没有单元测试，列在路线图里。

---

## 11. DSD 生成：三个静默出错的点

记录级文本交给 Dynamic String Distributor 后，出问题的不是游戏逻辑，
而是**配置文件本身**。三个坑都是实测踩出来的：

### ① `form_id` 格式不对会直接崩游戏

DSD 用 `std::stoul(str, nullptr, 16)` 解析 `form_id`，而且**不捕获异常**。

我们曾把 `(idx << 24) | local` 拼成 `str(idx) + "%06X" % local`，
产出 9 位十进制串 `133000924`，DSD 抛 `std::out_of_range`，游戏当场被杀：

```
Type: (std::out_of_range*)  Info: stoul argument out of range
DynamicStringDistributor.dll  Utils::convertToFormID  Utils.cpp:89
```

现在生成器写盘前自校验 `^[0-9A-F]{8}\|.+$`，任意一条不合格整体中止。

### ② 索引必须按游戏真实加载顺序算

两个陷阱叠在一起：

```
loadorder.txt   含未启用插件 → 从第一个未启用项起，索引整体偏移
plugins.txt     不含官方 5 个 master（隐式加载）→ 必须手动放最前
```

偏移不会报错，只会让 FormID 指向**别的对象**：文本被安静地写到无关物品上，
比崩溃难查得多。

### ③ ESL 不占普通槽位

轻量插件用 `0xFE | 轻量索引(12 位) | 对象ID(12 位)`，而且**不参与** 0~254 的
普通索引计数。混在一起数，它之后所有普通插件的索引都会少 1。

一个 259 插件的整合包里可能有 171 个带 ESL 标记的——这个偏移量足以让
整个 DSD 配置全错位。

管线本身的流程、命令与参数见 [`pipeline.md`](pipeline.md)。

---

## 12. 热路径的主动退让

`Translate` 在菜单打开期间**每帧、每个字符串**都会被调用。早期版本在未命中时
直接做三件带锁的事，等于让渲染线程持续和工作线程抢锁：

| 步骤 | 旧实现 | 问题 |
|---|---|---|
| `Learned::Find` | `shared_mutex` 读锁 | 与工作线程的 `unique_lock` 争用 |
| `Diagnostics::Miss` | 互斥锁 + 每条都写入 | 同一串每帧都记一次 |
| `Client::Submit` | 互斥锁 + `std::find` 线性扫描 | 锁内 O(n)，队列越长越慢 |

典型受害者是时钟串 `"11:58 AM"`：每帧未命中，于是每帧抢三次锁、做一次线性扫描。

三项退让：

**① 判重改哈希**

```cpp
std::unordered_set<std::string> pendingSet_, inFlightSet_;
if (pendingSet_.contains(src) || inFlightSet_.contains(src)) return;   // O(1)
```

**② 令牌桶限速**

```cpp
static constexpr int kSubmitPerSecond = 4;
// 每秒重置 4 个令牌，取不到就直接放弃这次提交
```

放弃是安全的：字符串下次命中依旧会 miss，重新提交即可。代价只是补译延后，
收益是工作线程不会再被无限灌满。

**③ 诊断采样**

同一串 3 秒内只记录一次，避免「每帧一条」把表格刷满、把锁占满。

### 更彻底的做法：把周期性写入换成一次性写入

同类的教训出现在一个龙吼冷却插件上：

```
每秒写一次 ShoutRecoveryMult = 100   → 与其它 mod 的龙吼回调抢状态，引发崩溃
启动时改一次龙吼表单的 recoveryTime  → 没有运行时竞争窗口
```

原则：**能改数据就不要反复改状态**。一次性写入只发生在加载阶段，之后
引擎看到的就是一份普通数据，不存在和别的 mod 抢同一处状态的窗口。
