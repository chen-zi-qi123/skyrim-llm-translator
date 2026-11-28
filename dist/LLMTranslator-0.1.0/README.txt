LLMTranslator 0.1.0
==================

给 Skyrim SE / AE 用的 LLM 翻译框架。
本项目【不包含翻译数据】——翻译库需自行生成或从社区获取。

安装
----
把 SKSE 目录整个丢进 Data 下（或用 MO2 安装本压缩包）：

    Data\SKSE\Plugins\LLMTranslator.dll
    Data\SKSE\Plugins\LLMTranslator.ini
    Data\SKSE\Plugins\LLMTranslator\   （放 translations.sktr / learned.tsv）

前置
----
- SKSE64 2.2.6+
- Address Library for SKSE Plugins
- 任意 OpenAI 兼容的 LLM 服务（llama.cpp / Ollama / vLLM / 云端）

首次使用
--------
1. 编辑 Data\SKSE\Plugins\LLMTranslator.ini，填 [LLM] 的 Endpoint / ApiKey / Model
   - Endpoint 可写 https://host:port/v1，会自动补成 /v1/chat/completions
   - Model 必须是该服务上真实存在的模型名（可用 GET /v1/models 查询）
2. 启动游戏，看 Documents\My Games\Skyrim Special Edition\SKSE\LLMTranslator.log
   期待看到：
       parsed ini: hook=... lang=... model=...
       cache ready: N entries
       [hook] BSScaleformTranslator::Translate patched
       ready (target language: ...)
3. 左上角会播报 LLM 连通性（成功/失败各一条）

开关与退路（ini 的 [General]）
------------------------------
    Enabled = true          总开关
    EnableHook = false      界面文本钩子（vtable 替换，风险最高，默认关）
    EnableFormRename = false 旧的表单改名（已由 DSD 取代，默认关）

出问题先关 EnableHook，其余功能不受影响。

翻译库从哪来
------------
仓库提供工具，不含数据：

    python tools/extract.py <插件> out.jsonl     # 提取待翻译文本
    python tools/make_db.py  tr.jsonl x.sktr     # 生成界面文本库
    python tools/make_dsd.py <插件> tr.json x/   # 生成 DSD 配置（记录级）

运行时没命中的串会写 Data\SKSE\Plugins\LLMTranslator\untranslated.tsv，
翻好后重新生成库即可。

许可证
------
代码 MIT。本项目不分发游戏资源与翻译数据。
