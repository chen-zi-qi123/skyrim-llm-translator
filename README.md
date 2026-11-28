# Skyrim LLM Translator

给 Skyrim SE/AE 用的**LLM 驱动汉化框架**：预翻译 + 运行时异步补译，翻译数据存在二进制文件里，可由社区共同维护。

> 目标不是"再做一个汉化包"，而是把 **翻译数据的生产、共享、热更新** 变成一套可维护的工程。

---

## 它解决什么问题

传统汉化包的问题：

| 问题 | 现状 | 本项目 |
|---|---|---|
| 只服务一种语言 | 每个语种一个汉化包 | **配置目标语言**，同一套数据格式支持任意语种 |
| 长文本翻不了 | 受 `.pex` 字符串等长限制，只能压缩 | 二进制库无长度限制，长说明可完整翻译 |
| 新增 mod 要等汉化组 | 周期以月计 | 运行时异步补译，二次打开即中文 |
| 翻译分散在各处 | `Interface\Translations`、`.pex`、`.esp` 各改各的 | 统一 `hash(原文) → 译文` 数据库 |
| 改错难回滚 | 覆盖原文件 | 全部走缓存，删文件即还原 |

---

## 架构

```
                     ┌──────────────────────────────┐
   游戏进程          │  Hook 层（渲染线程，只读）    │
                     │                              │
   BSTranslator::Translate  ─┐                    │
   TESFullName::GetFullName ─┤→ Guard：能不能翻？   │
   TESDescription::GetText  ─┘        │            │
                                      ↓            │
                             Cache.Lookup(hash)    │
                             命中 → 返回译文        │
                             未命中 → 入队 + 原文   │
                                      │            │
                     ┌────────────────┘            │
                     │  工作线程（2~3）             │
                     │  POST → LLM（localhost）     │
                     │  超时退避 / 去重 / 限流       │
                     │  结果 → 写 mmap + 原子发布    │
                     └──────────────────────────────┘
                                    ↓
                          translations.sktr（二进制库）
                                    ↕
                     off-line 工具：导入/导出/合并/预翻译
```

### 为什么「异步」也够用

`BSTranslator::Translate` 在菜单打开期间**每帧都被调用**。异步结果写回缓存后，**同一帧或下一帧**就会显示译文——不用重启，用户看到的是"卡半秒然后变中文"。

只有两类需要重载：背包里已缓存的物品名、已打开书籍的正文。

---

## 关键设计决策

### 1. 二进制存储：mmap + 开放寻址

```
文件头       magic "SKTR" | u16 version | u8 srcLang | u8 dstLang | u32 count | u32 capacity
索引区       条目 { u64 hash; u32 offset; u32 len; }   开放寻址，线性探测
字符串区     UTF-8 原文\0译文\0
```

- 启动 `CreateFileMapping` 一次，查表就是一次内存访问，**零解析**
- 追加写 + 定期压实（碎片 > 30% 时重写）
- 1000 条 ≈ 40 KB

详见 [`docs/binary-format.md`](docs/binary-format.md)。

### 2. 目标语言是配置项

```ini
; Data\SKSE\Plugins\LLMTranslator.ini
[Target]
Language = zh-CN          ; 也可以是 en, ja, ru, ko ...
```

翻译请求里语言是变量，插件本身不假设任何语种。**同一份代码可以服务所有语言社区**。

### 3. 只翻「能翻」的东西

`Guard` 层硬性规则（防止把函数名/键名/路径翻掉）：

```
✔ 必须含空格（排除 AddHeaderOption / SetText / DDS 路径这类标识符）
✘ 排除含 $ 前缀（$KEY 由翻译文件系统处理）
✘ 排除含 .esp/.esm/.pex/.nif 等扩展名
✘ 排除含 %s %d {0} 等占位符的（交由原系统处理）
✘ 长度 > 800 字节跳过（书籍正文走独立通道）
```

### 4. 缓存即数据库，可热更新

- 监听文件 mtime，改动后重新 mmap → 拉取别人的库不用重启游戏
- 导出 JSONL 供 Git PR 审核
- 冲突按"最后修改时间"取胜

---

## 构建

### 依赖

| 组件 | 版本 | 说明 |
|---|---|---|
| Visual Studio 2022 | ≥ 17.8 | 需 "使用 C++ 的桌面开发" 工作负载 |
| CMake | ≥ 3.24 | |
| vcpkg | latest | 依赖管理（CommonLibSSE-NG 要求） |
| CommonLibSSE-NG | main | 通过 vcpkg manifest 拉取 |

### 本地构建

```powershell
git clone --recursive https://github.com/<you>/skyrim-llm-translator
cd skyrim-llm-translator
cmake --preset release
cmake --build build/release --config Release
```

产物：`build/release/LLMTranslator.dll`

### 不想装环境？

推送后 GitHub Actions 会自动构建并上传 artifact（`.github/workflows/build.yml`）。
**Fork → 改代码 → 提 PR → 直接下载编译好的 DLL**，本地一个编译器都不用装。

---

## 运行时依赖

| 组件 | 说明 |
|---|---|
| SKSE64 2.2.6+ | AE 1.6.1170 |
| Address Library | 必须 |
| LLM 服务 | 任意 OpenAI 兼容接口（llama.cpp / Ollama / vLLM / 云端） |

```ini
[LLM]
Endpoint = http://127.0.0.1:8080/v1/chat/completions
ApiKey   = 00000000
Model    = Qwen3-8B
TimeoutMs = 2000
Workers  = 2
MaxInflight = 8
```

---

## 路线图

- [x] 数据格式设计（`.sktr`）
- [x] 离线预翻译管线（Python，导出种子库）
- [ ] Hook 层：`BSTranslator` / `TESFullName` / `TESDescription`
- [ ] mmap 缓存 + 原子快照
- [ ] 异步客户端 + 退避重试
- [ ] 热重载
- [ ] GitHub Actions 自动构建
- [ ] 社区库同步（可选，opt-in）

---

## 许可证

- **代码**：MIT
- **翻译数据**（`.sktr` / `.jsonl`）：CC-BY-SA 4.0 —— 允许二次分发，但需署名并以相同方式共享

---

## 免责
本项目仅处理界面文本的机器翻译，不包含任何游戏资源。使用者需自行持有正版游戏与相关 mod 授权。
