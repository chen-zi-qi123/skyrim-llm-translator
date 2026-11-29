# 离线翻译管线

运行时钩子只负责「界面文本 + 未命中补译」。**记录级文本**（物品名、地名、
NPC 名、法术名、对话）走离线管线，产物交给 Dynamic String Distributor（DSD）。

```
插件 ──extract.py──▶ worklist.jsonl ──translate_worklist.py──▶ progress.jsonl
                                                    │
                                                    └──progress_to_dsd.py──▶ DSD JSON
```

## 1. 提取（tools/extract.py）

按子记录抓文本，用**内容判定**而不是只看记录类型：

| 子记录 | 判定方式 | 原因 |
|---|---|---|
| `FULL` `DESC` `ITXT` `CNAM` `NAM1` | 按内容（`looks_text`） | 这些在任何记录里都是纯文本，可按内容收，能覆盖 `STAT`/`MSTT`/`TREE` 等未列入白名单的类型 |
| `RNAM` `NNAM` `DATA` `BPTN` | 按类型白名单 | 在部分记录里是 FormID 或二进制结构 |

> 历史事故：`NPC_` 的 `RNAM` 是**种族 FormID**，被当文本翻译成 `%s`，
> 种族指针变成 0，进游戏即崩。所以二进制歧义子记录必须走类型判断。

提取时同时记录 `plugin / formid / sig / sub / text`，后续全靠这四个字段定位。

## 2. 翻译（tools/translate_worklist.py）

- 按**原文去重**：同一句出现在几十条记录里也只翻一次
- 批处理 + 严格对齐：返回行数必须与条目数**完全相等**才按顺序对齐，
  否则整批作废改为单条重试
  > 历史事故：批量请求时模型少输出一行，顺序对齐导致后续每条译文
  > 都落到下一条原文上，出现「整段物品描述塞进物品名」
- 校验（宁可少翻，不写坏）：必须含中文、中文占比不能过低（允许
  `Skyrim`/`SexLab` 这类专有名词）、不含 `\n` 字面量、短原文不得长出超长译文
- 可续跑：进度按原文记录，进程被杀后重跑自动跳过

环境变量：`LLM_URL` `LLM_KEY` `LLM_MODEL` `LLM_BATCH` `LLM_DELAY`
`LLM_MAXTOK` `LLM_TIMEOUT` `LLM_SHORT`

> 注意：DeepSeek 这类会消耗 reasoning token 的模型，`max_tokens` 给小了会
> 出现 **HTTP 200 但 content 为空**，看起来像服务端故障。

## 3. 生成 DSD 配置（tools/progress_to_dsd.py）

产出 `DynamicStringDistributor/<插件>/<插件>.json`：

```json
{
  "form_id": "85000924|Devious Curses.esp",
  "type": "ARMO FULL",
  "original": "Black Leather Slave Harness",
  "string": "黑色皮革奴隶束身带"
}
```

### 三条硬约束

**① `form_id` 必须是 8 位十六进制 + `|` + 插件名**

DSD 用 `std::stoul(..., 16)` 解析并且**不捕获异常**，格式不对直接
`std::out_of_range` 崩游戏。生成器写盘前会自校验，任意一条不合格就整体中止。

**② 索引必须按游戏真实加载顺序算**

两个坑：

- `loadorder.txt` 含未启用插件，按它排行号会让第一个未启用项之后的索引整体偏移
- `plugins.txt` 不含官方 5 个 master（隐式加载），必须手动放最前

正确顺序 = `Skyrim.esm, Update.esm, Dawnguard.esm, HearthFires.esm,
Dragonborn.esm` + `plugins.txt` 中启用的插件（保持原顺序）。

**③ 轻量插件（ESL）单独计数**

ESL 的 FormID 是 `0xFE | 轻量索引(12 位) | 对象ID(12 位)`，而且**不占用**
普通 0..254 的槽位。混在一起数会让普通插件索引偏移，FormID 指到别的对象，
静默改错文本比崩溃更难查。

## 4. 为什么用 DSD 而不是直接改 esp

- 不改插件文件，不会有二进制字段被误写（`RNAM` 事故的根因）
- 能处理**本地化插件**：这类插件的名称在文件里是字符串 ID，运行期才解析，
  改内存或改文件都碰不到
- 不满意删 JSON 即还原

## 5. 验证到什么程度

已在 255 插件的整合包上跑通全流程：提取 → 翻译 3607 条唯一文本（清单共 4021 条，完成度 90%） →
生成 6775 条 DSD 记录（90 个插件，含 1648 条 ESL），生成器自校验通过。

**真机状态要说清楚**：

- 早期版本（FormID 按 `loadorder.txt` 位次、`form_id` 拼成十进制）曾导致
  DSD 抛 `std::out_of_range` 崩游戏 —— 这个问题已定位并修掉
- 按当前算法（运行时顺序 + ESL 单独计数）生成的配置**尚未在真机载入验证**

所以「能生成」是已验证的，「索引一定对」还需要进游戏确认：
找一个本整合包里已知的装备（例如 DSD JSON 里某条 `ARMO FULL`），
进游戏看物品名是否变成对应中文。如果对不上，说明索引仍有偏差，
按 `form_id` 前缀反查是哪一段算错。
