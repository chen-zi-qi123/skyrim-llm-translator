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

## 翻译库从哪来

仓库只提供**格式与工具**，不含任何翻译数据（`data/` 已在 `.gitignore` 中）。两条路自己选：

**① 自己生成**

```powershell
# 1) 准备一份 JSONL（每行 {"src": "原文", "dst": "译文"}）
# 2) 编译成二进制库
python tools/make_db.py my.jsonl data/translations.sktr --src en --dst zh-CN
# 3) 放进 Data\SKSE\Plugins\LLMTranslator\translations.sktr
```

JSONL 可以从 `.esp/.esm/.pex` 里提取，也可以由本地 LLM 批量翻译产出（提示词与校验逻辑参考 `tools/`）。

**② 用诊断结果补齐**

运行一段时间后，插件会把「遇到过但库里没有」的字符串写到：

```
Data\SKSE\Plugins\LLMTranslator\untranslated.tsv
```

格式 `来源<TAB>原文`，去重、上限 5000 条（`[Diagnostics]` 可调）。
把它翻成 JSONL 再跑 `make_db.py`，就能补齐缺口——**这是本项目推荐的迭代方式**。

**③ 用别人分享的库**

社区里若有人分发 `.sktr`/`.jsonl`，直接拿来放同路径即可。
来源可信度、授权与内容准确性由你自行判断，本项目不对第三方数据负责。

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
git clone --recursive https://github.com/chen-zi-qi123/skyrim-llm-translator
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

> 下面 ini 里的 `ApiKey = 00000000` 是 **llama.cpp 用 `--api-key 00000000` 启动时的默认值**，
> 不是任何真实凭据。用云端服务时改成你自己的 key，并且**不要提交 `.env` 或改过的 ini**。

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
- [x] 离线预翻译管线（Python，JSONL ⇄ `.sktr`）
- [x] `Cache`：mmap 映射 + 开放寻址查表 + 原子快照
- [x] `Client`：WinHTTP 异步请求 + 去重 + 退避重试
- [x] `Settings`：ini 解析（目标语言、端点、并发、超时）
- [x] **Hook：`BSScaleformTranslator::Translate`**（MCM / 菜单 / UI 文本）
- [x] **物品名：表单改名，不用钩子**（`TESFullName::SetFullName` 直接改写内存）
- [x] GitHub Actions 自动构建
- [ ] 书籍 / 说明：`TESDescription::GetDescription`
- [x] 诊断导出：`untranslated.tsv`（运行时未命中的串，可直接喂给自己的库）
- [ ] 运行时学习写回磁盘（`PersistLearned`）
- [ ] 热重载（监听 `.sktr` mtime）
- [ ] 社区库同步（可选，opt-in）

### 当前的覆盖范围与手段

| 文本 | 手段 | 状态 |
|---|---|---|
| SkyUI / MCM / 菜单 / 提示 | 钩 `BSScaleformTranslator::Translate` | ✅ |
| 背包 / 世界的物品名 | **不钩**：加载后遍历表单，`TESFullName::SetFullName` 直接改名 | ✅ |
| 书籍正文 / 物品说明 | **不做运行时改写**（见下），由离线管线处理 | ⬜ |

**为什么书籍正文不做运行时翻译**：`TESDescription` 内部存的是 `BGSLocalizedStringDL`，
只有 **4 字节的文件内偏移**，不是字符串指针。要在运行期替换只能 hook `GetDescription`，
风险高收益低——这类长文本用 `tools/` 的离线管线（改 esp）更稳。

**为什么物品名不用钩子**：`TESForm` 的各个子类都继承 `TESFullName`，
只要在 `kDataLoaded` / `kPostLoadGame` / `kNewGame` 时遍历 `TESDataHandler` 的表单数组，
把命中缓存的名称写回即可。少一个钩子 = 少一分和别的 mod 冲突的可能，
也不需要处理"名字每帧被重新读取"的问题。

实现细节：**先调用原版 `Translate`**，让 `$KEY` 翻译文件照常生效；只有当原版**没有**翻译
（`kTranslated` 标志未置位）时，才拿 key 去查我们的库——所以不会和任何现有翻译冲突。

---

## 关于生成式 AI 参与

本项目在开发与生产过程中**使用了生成式人工智能**，我们对此保持透明：

| 环节 | AI 参与程度 |
|---|---|
| 代码骨架、构建脚本、CI 配置 | 起草为主，维护者审阅后合入 |
| 文档（README / BUILD / 格式规范） | 起草为主，人工修订 |
| 翻译数据 | 本项目**不随仓库分发**。使用者用 `tools/` 自行生成时，产出由本地部署的开源大模型批量生成，经规则校验（占位符一致、长度上限、反重复、反半翻译） |
| 调试（日志分析、崩溃定位） | 辅助分析，结论由维护者复核 |

**这意味着什么：**

- 机器译文会出现误译、漏译、术语前后不一致。**发现错误请直接提 Issue 或 PR**，这是本项目把翻译数据与代码分离的原因之一。
- 本项目不含翻译数据；使用者自行生成的内容归其自己所有，不受本项目许可证约束。
- 若你所在的组织不允许引入 AI 生成内容，可以**只用代码、自备翻译库**：库文件是外置的，插件在没有库时自动退化为"运行时学习"模式。
- AI 生成的代码不构成任何安全或性能保证，关键路径由维护者复核。

我们不做"AI 生成了就完事"的事：这个项目的价值恰恰在于**让机器产出可以被人类审查、修订、合并**。

## 开发

### 安全推送

改完代码后**不要**直接 `git push`，用带预检的脚本：

```powershell
# 1) 复制模板并填写 token（.env 已被 .gitignore 排除，不会提交，也不会留在命令历史里）
Copy-Item .env.example .env
notepad .env            # 填 GITHUB_TOKEN=<你的 token>

# 2) 预检 + 本地编译 + 确认后推送
python scripts/push.py --build

# 3) 只想看预检结果，不提交不推送
python scripts/push.py --dry-run
```

`push.py` 读取 token 的顺序：环境变量 `GITHUB_TOKEN` → 根目录 `.env`。
两者都没有时**不会推送**，只提交到本地。token 只在 push 时拼进一次性 URL，不写入 `.git/config`。

`push.py` 读取 token 的顺序：环境变量 `GITHUB_TOKEN` → 仓库根目录 `.env` 中的 `GITHUB_TOKEN=...`。
两者都没有时**不会推送**，只提交到本地。token 只在 push 时拼进一次性 URL，不写入 `.git/config`。

预检会拦下：

- 泄露的 token / 私钥 / AWS key / `password=` 赋值（输出自动打码）
- 超过 5 MB 的文件
- `.gitignore` 遗漏产物目录（`build/` `vcpkg_installed/` `extern/CommonLibSSE-NG/`）
- 误把上述目录加入版本控制

## 许可证

- **代码**：**MIT**（见 [LICENSE](LICENSE)）

---

## 免责
本项目仅提供界面文本的翻译框架与工具，不包含任何游戏资源，也不分发翻译数据。使用者需自行持有正版游戏与相关 mod 授权。
