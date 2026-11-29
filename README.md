# Skyrim LLM Translator

给 Skyrim SE/AE 用的**翻译工具链 + 运行时补译框架**。

不是又一个汉化包，而是把「翻译数据怎么生产、怎么落地、怎么被运行时用上」做成一套可维护的工程。

---

## 设计原则：分层，各自做擅长的事

Skyrim 的文本分成两种，处理方式完全不同：

| 层级 | 例子 | 谁来做 | 为什么 |
|---|---|---|---|
| **记录级** | 物品名、装备描述、NPC 名、场景名、法术名 | **Dynamic String Distributor (DSD)** | 本地化插件（原版 + DLC）的名称存的是**字符串 ID 而不是指针**，直接改内存会写坏数据；DSD（Nexus 上的现成插件）按 `FormID + 子记录类型` 定位，本身能处理这类记录 |
| **界面级** | MCM 面板、菜单、HUD 提示 | **本项目自己的 Scaleform 钩子** | DSD 不管界面文本；这类文本走 `GFxTranslator::Translate`，钩子最直接 |
| **图书正文** | 书籍、信件 | **离线改写插件**（`make_db.py` 的姐妹工具） | 正文很长且带排版标记，运行期替换风险高、收益低 |

我们提供的价值是 **「翻译数据 + 工具链 + 运行时补译」**，而不是重复实现 DSD 已经做好的事。

---

## 三层结构

```
① 生产：从插件提取文本 → LLM 批量翻译 → 校验
        │
        ├─→ 记录级  →  生成 DSD JSON   （交给 DSD 应用）
        ├─→ 界面级  →  编译 .sktr      （交给本插件应用）
        └─→ 图书正文 →  改写 .esp/.esm （离线产出，不进运行时）

② 运行时：本插件
        ├─ 钩 BSScaleformTranslator::Translate → 查 .sktr → 替换界面文本
        ├─ 查不到 → 异步请求 LLM → 结果写 learned.tsv（下次启动生效）
        └─ 再把「遇到过但没翻」的串写入 untranslated.tsv

③ 维护：翻译库是外置文件，可热替换、可分享
```

---

## 工具

| 工具 | 作用 |
|---|---|
| `tools/extract.py` | 从插件提取待翻译文本（纯文本子记录按内容判定，二进制歧义子记录按类型白名单） |
| `tools/translate_worklist.py` | 批量翻译清单：按原文去重、严格对齐、可续跑、可多进程分片 |
| `tools/progress_to_dsd.py` | 翻译进度 + 清单 → **DSD 配置**（记录级），含 FormID 自校验 |
| `tools/make_db.py` | 从 JSONL → **`.sktr` 二进制库**（界面级） |
| `tools/make_dsd.py` | 早期版本：从「插件 + 翻译表」直接生成 DSD（保留兼容，新流程用 `progress_to_dsd.py`） |
| `scripts/push.py` | 带预检的安全推送（密钥扫描 / 体积 / 忽略规则 / 编译门槛） |
| `tests/selftest` | 脱离游戏的单元测试（ini 解析、路径解析、`.sktr` 查表） |

### 离线管线（记录级文本）

```
插件 ──extract.py──▶ worklist.jsonl ──translate_worklist.py──▶ progress.jsonl
                                              └──progress_to_dsd.py──▶ DSD JSON
```

完整说明见 [`docs/pipeline.md`](docs/pipeline.md)，其中三条硬约束（FormID 格式、
加载索引按真实运行时顺序、ESL 单独计数）都各有一次事故背景。

### 记录类型白名单（这是一个坑）

同一个子记录签名在不同记录里含义完全不同：

```
RNAM  INFO 里是对话文本
      NPC_ 里是**种族 FormID**（4 字节二进制）
NNAM  MESG 里是按钮文本
      其它记录里多为二进制
```

所以提取时必须 `(记录类型, 子记录)` 成对判断。早期版本漏了这一步，
把 SD+ 某个 NPC 的种族 ID 翻成了 `%s`，导致游戏在生成该 NPC 时崩溃。

**现在分两类处理**：

- `FULL` / `DESC` / `ITXT` / `CNAM` / `NAM1` —— 在任何记录里都是纯文本，
  按**内容**判定即可，这样 `STAT` / `MSTT` / `TREE` 等未列入白名单的类型也能覆盖
- `RNAM` / `NNAM` / `DATA` / `BPTN` —— 有二进制或 FormID 歧义，继续走类型白名单

---

## 数据格式

界面文本用 `.sktr`（mmap + 开放寻址，FNV-1a 64 与 Python 侧一致），
规范见 [`docs/binary-format.md`](docs/binary-format.md)。

记录级文本不自定义格式，直接产出 DSD 的 JSON：

```json
{
  "form_id": "05000802|ccafdsse001-dwesanctuary.esm",
  "type": "ARMO FULL",
  "original": "Black Leather Harness",
  "string": "黑色皮革束身带"
}
```

---

## 配置与报错行为

配置只有一个 ini：`Data\SKSE\Plugins\LLMTranslator.ini`（没有 MCM）。

| 情况 | 行为 |
|---|---|
| ini 缺失 / 缺必填项（`Language` `Endpoint` `Model`） | 游戏内提示具体缺什么，**不安装钩子**，不套用任何默认值 |
| 翻译库不存在 | 提示「仅运行时学习」，其余功能正常 |
| LLM 服务连不上 | **首次失败播报一次**，本次显示原文 |
| 钩子安装失败 | 提示 + error 日志；记录级（DSD）不受影响 |

提示有去重与配额：**同一条只播一次，一次游戏最多 10 条**，并同时写入 `SKSE\LLMTranslator.log`。

设计取舍：不猜能跑通的默认值——那会让配错的人以为插件在工作，实际只返回英文，
比直接报错更难排查。

---

## 开关（出问题时的退路）

```ini
[General]
Enabled = true            ; 总开关
EnableHook = false        ; 界面钩子（vtable 替换，风险最高）
EnableFormRename = false  ; 旧的内存改名；交给 DSD 后默认关闭
```

三级降级：整体关闭 → 只关钩子 → 只关改名。每级都不影响其它功能。

---

## 构建

见 [`BUILD.md`](BUILD.md)。要点：

```powershell
git clone https://github.com/chen-zi-qi123/skyrim-llm-translator
# 装 VS 生成工具 + CMake + vcpkg，把 CommonLibSSE-NG 放到 extern/
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build build --config Release
```

产物必须**静态链接**（`x64-windows-static`）：动态依赖 `spdlog.dll`/`fmt.dll` 会让
SKSE 加载失败（日志里表现为 `handle 0`），而且极易和别的 mod 带的同名 DLL 冲突。

不想装环境？推送到 GitHub 后 CI 自动构建并上传 artifact。

---

## 自测

```powershell
cmake -B build-test -S tests
cmake --build build-test --config Release
.\build-test\Release\selftest.exe
```

覆盖：ini 布尔解析（`GetPrivateProfileIntW` 会把 `true` 读成 0）、
ini 路径解析（相对路径必须相对 `Data` 目录）、`.sktr` 布局与哈希一致性、
ASCII 判定（本地化名称必须跳过）。

---

## 路线图

- [x] `.sktr` 格式 + `make_db.py`
- [x] 插件提取（按记录/子记录白名单）
- [x] **DSD 配置生成**（记录级文本交给 DSD）
- [x] 界面钩子（`BSScaleformTranslator::Translate`）
- [x] 异步 LLM 客户端（WinHTTP，去重 + 退避）
- [x] 运行时学习（`learned.tsv`，下次启动生效）
- [x] 诊断导出（`untranslated.tsv`）
- [x] 脱离游戏的单元测试
- [x] GitHub Actions 自动构建
- [ ] 学习结果自动并入 DSD 配置
- [x] 翻译质量校验（长度异常 / 列表错位 / 半翻译自动剔除）

---

## 已知限制

- **ESL 插件**（`.esl` / 带 ESL 标记的 `.esp`）的 FormID 是 `0xFE | 轻量索引 | 对象ID`，
  且不占普通 0~254 槽位。`progress_to_dsd.py` 已按此规则生成并单独计数；
  早期 `make_dsd.py` 会跳过它们。
- **图书正文**不做运行时替换，走离线改写。
- 机器译文会有误译（例如把 `Clamps` 译成「口塞」）。发现请提 Issue 或直接改 JSON。

---

## 许可证

代码 **MIT**（见 [LICENSE](LICENSE)）。本项目**不分发翻译数据**——库由使用者自行生成或从社区获取。
