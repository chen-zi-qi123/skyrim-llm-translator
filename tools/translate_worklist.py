# -*- coding: utf-8 -*-
"""批量翻译工作清单（按唯一文本去重 + 失败单条重试），可续跑。

用法:
    python translate_worklist.py <worklist.jsonl> <progress.jsonl> [插件名过滤] [预算秒]

环境变量:
    LLM_URL / LLM_KEY / LLM_MODEL

进度文件格式（每行一条）: {"text": "...", "dst": "..."}
按「原文」去重：同一个串在多条记录里只翻一次，产出 DSD 配置时再展开。
"""
import hashlib
import json
import os
import re
import sys
import time
import urllib.request

API_DEFAULT = "http://127.0.0.1:8080/v1/chat/completions"
MODEL_DEFAULT = "Qwen3-8B"

SYS = ("You are a game localization engine. Translate each line into zh-CN.\n"
       "Rules:\n"
       "- Output exactly the same number of lines, in the same order.\n"
       "- No numbering, no quotes, no explanations, one translation per line.\n"
       "- Keep it short: this is an item name or UI label.\n"
       "- Preserve %s / {0} placeholders verbatim.\n"
       "- Proper nouns may be transliterated.\n")

def post(text, timeout=None):
    timeout = timeout or float(os.environ.get("LLM_TIMEOUT", "45"))
    payload = {
        "model": os.environ.get("LLM_MODEL", MODEL_DEFAULT),
        "messages": [{"role": "system", "content": SYS},
                     {"role": "user", "content": text}],
        "temperature": 0.1, "max_tokens": int(os.environ.get("LLM_MAXTOK", "1024")),
    }
    req = urllib.request.Request(
        os.environ.get("LLM_URL", API_DEFAULT),
        data=json.dumps(payload, ensure_ascii=False).encode("utf-8"),
        headers={"Content-Type": "application/json",
                 "Authorization": "Bearer " + os.environ.get("LLM_KEY", "")})
    op = urllib.request.build_opener(urllib.request.ProxyHandler({}))
    with op.open(req, timeout=timeout) as r:
        j = json.loads(r.read().decode("utf-8"))
    return j["choices"][0]["message"].get("content", "").strip()


def ask_batch(texts):
    """texts: [str] → [str|None]（等长）。容错：去编号、允许少量行数偏差。"""
    prompt = "\n".join(texts)
    out = post(prompt)

    lines = []
    for raw in out.splitlines():
        s = raw.strip()
        if not s:
            continue
        # 去掉模型自作主张加的编号前缀
        s = re.sub(r"^\s*\d+\s*[.、．\):：]\s*", "", s).strip()
        if not s:
            continue
        lines.append(s)

    # 行数必须严格相等才能按顺序对齐。少一行/多一行都说明模型合并或拆分了条目，
    # 此时顺序对齐会让「第 N 条译文」落到「第 N+1 条原文」上 —— 宁可整批作废，
    # 交给单个重试，也不能写入错位译文。
    if len(lines) != len(texts):
        return [None] * len(texts)
    return lines


def ok(src, dst):
    """质量校验：宁可少翻，也不写坏。

    注意：译文里**允许**保留专有名词（Skyrim / SexLab / CBPC 等），
    只要中文占主体即可。早期用「不得出现小写英文单词」过严，
    把「检测到 Skyrim VR 时显示。」这类正常译文也毙掉了。
    """
    if not dst or src == dst:
        return False
    cjk = len(re.findall(r"[\u4e00-\u9fff]", dst))
    lat = len(re.findall(r"[A-Za-z]", dst))
    if cjk == 0:
        return False
    if lat > cjk * 2 and lat > 12:          # 明显还是英文
        return False
    if "\\n" in dst:                       # 字面量转义
        return False
    if dst.count("1.") > 1 or dst.count("2.") > 1:
        return False
    if len(src) <= 40 and len(dst) > len(src) * 2.5 + 8:
        return False
    return True


def main():
    wl_path, prog_path = sys.argv[1], sys.argv[2]
    only = sys.argv[3] if len(sys.argv) > 3 else None
    budget = float(sys.argv[4]) if len(sys.argv) > 4 else 120
    shard_idx = int(sys.argv[5]) if len(sys.argv) > 5 else 0
    shard_total = int(sys.argv[6]) if len(sys.argv) > 6 else 1

    uniq = {}
    for line in open(wl_path, encoding="utf-8"):
        it = json.loads(line)
        if only and only.lower() not in it["plugin"].lower():
            continue
        t = it["text"]
        if len(t) >= 4 and t not in uniq:
            uniq[t] = it
    done = {}
    if os.path.exists(prog_path):
        for line in open(prog_path, encoding="utf-8"):
            try:
                j = json.loads(line)
                done[j["text"]] = j["dst"]
            except Exception:
                pass
    # 额外进度文件（分片并行时，跳过其它分片已完成的文本）
    extra = os.environ.get("LLM_EXTRA_PROG", "")
    for fp in [x for x in extra.split(";") if x and os.path.exists(x)]:
        for line in open(fp, encoding="utf-8"):
            try:
                done.setdefault(json.loads(line)["text"], None)
            except Exception:
                pass

    def mine(t):
        if shard_total <= 1:
            return True
        # 用 md5 而不是内置 hash()：后者受 PYTHONHASHSEED 影响，
        # 多进程分片时同一串会被分到不同片，导致重复翻译 + 覆盖不全
        d = int.from_bytes(hashlib.md5(t.encode("utf-8")).digest()[:4], "little")
        return d % shard_total == shard_idx

    todo = [t for t in uniq if t not in done and mine(t)]
    print(f"唯一文本 {len(uniq)} 条，已完成 {len(done)}，待译 {len(todo)}", flush=True)

    t0 = time.time()
    okc = 0
    with open(prog_path, "a", encoding="utf-8") as out:
        # 长文本单独处理（批处理里会拖慢请求、触发服务端断开）
        SHORT_LIMIT = int(os.environ.get("LLM_SHORT", "200"))
        short_todo = [t for t in todo if len(t) <= SHORT_LIMIT]
        long_todo  = [t for t in todo if len(t) > SHORT_LIMIT]
        print(f"  短文本 {len(short_todo)} 条（批处理），长文本 {len(long_todo)} 条（单条）", flush=True)
        todo = short_todo + long_todo

        # 第一轮：只批处理短文本
        i = 0
        while i < len(short_todo) and time.time() - t0 <= budget:
            BS = int(os.environ.get("LLM_BATCH", "8"))
            batch = short_todo[i:i + BS]
            try:
                res = ask_batch(batch)
            except Exception as e:
                print("  批量失败:", str(e)[:60], flush=True)
                time.sleep(6)                      # 服务端限流时退避
                res = [None] * len(batch)
            for src, dst in zip(batch, res):
                if ok(src, dst):
                    out.write(json.dumps({"text": src, "dst": dst}, ensure_ascii=False) + "\n")
                    okc += 1
                    done[src] = dst
            out.flush()
            i += len(batch)
            d = float(os.environ.get("LLM_DELAY", "0"))
            if d > 0:
                time.sleep(d)              # 主动限速，避免服务端断连
        # 第二轮：长文本 + 批量失败项，逐个处理
        left = [t for t in todo if t not in done]
        for src in left:
            if time.time() - t0 > budget:
                break
            try:
                res = ask_batch([src])
                dst = res[0]
            except Exception:
                continue
            if ok(src, dst):
                out.write(json.dumps({"text": src, "dst": dst}, ensure_ascii=False) + "\n")
                okc += 1
                done[src] = dst
                out.flush()
    print(f"本轮新增 {okc} 条，累计 {len(done)}/{len(uniq)}，用时 {time.time()-t0:.0f}s", flush=True)


if __name__ == "__main__":
    main()
