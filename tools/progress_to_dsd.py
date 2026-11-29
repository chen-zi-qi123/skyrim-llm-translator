# -*- coding: utf-8 -*-
"""把「工作清单 + 翻译进度」转成 Dynamic String Distributor 的 JSON 配置。

用法:
    python progress_to_dsd.py <worklist.jsonl> <progress.jsonl> <输出目录> \
           <loadorder.txt> [插件搜索目录;目录2] [plugins.txt]

输出结构（DSD 约定）:
    <输出目录>/<插件名>/<插件名>.json

三条安全约束（都来自实际事故）:
  1. form_id 必须是 8 位十六进制 + '|' + 插件名。DSD 用 stoul 解析，
     格式不对会抛 std::out_of_range，而它不捕获 —— 直接崩游戏。
  2. 只写 FULL/DESC/ITXT/CNAM/NAM1。DATA/BPTN/RNAM/NNAM 在部分记录里
     是二进制或 FormID，写进去等于篡改二进制字段。
  3. ESL 插件跳过。轻量插件的 FormID 前缀是 FE + 轻量索引，按加载顺序
     推算会指到别的对象，静默写错文本比崩溃更难查。
"""
import collections
import json
import os
import re
import struct
import sys

SAFE_SUBS = {"FULL", "DESC", "ITXT", "CNAM", "NAM1"}
FORM_ID = re.compile(r"^[0-9A-F]{8}\|.+$")


def index_plugins(dirs):
    """文件名(小写) → 完整路径。只索引 .esp/.esm/.esl。"""
    found = {}
    for root in dirs:
        if not root or not os.path.isdir(root):
            continue
        base_depth = root.rstrip("\\/").count(os.sep)
        for cur, subs, files in os.walk(root):
            if cur.count(os.sep) - base_depth > 4:
                subs[:] = []
                continue
            for f in files:
                if f.lower().endswith((".esp", ".esm", ".esl")):
                    found.setdefault(f.lower(), os.path.join(cur, f))
    return found


def is_light(path):
    """ESL / 轻量 master：TES4 头的 flag 0x200，或扩展名为 .esl。"""
    if path is None:
        return None                      # 未知：调用方按不安全处理
    if path.lower().endswith(".esl"):
        return True
    try:
        head = open(path, "rb").read(24)
    except OSError:
        return None
    if head[:4] != b"TES4":
        return None
    return bool(struct.unpack_from("<I", head, 8)[0] & 0x200)


OFFICIAL = ["skyrim.esm", "update.esm", "dawnguard.esm", "hearthfires.esm", "dragonborn.esm"]


def runtime_order(lo_path, plugins_path):
    """按游戏实际加载顺序返回插件名列表（小写）。

    这里有两个坑，都踩过：
      - loadorder.txt 含未启用的插件，直接用它排行号会让第一个未启用项之后的
        索引整体偏移，FormID 就指到别的对象上了；
      - plugins.txt 不含官方 5 个 master（隐式加载），必须手动放最前。
    """
    loadorder = []
    if lo_path and os.path.exists(lo_path):
        loadorder = [l.strip() for l in open(lo_path, encoding="utf-8-sig")
                     if l.strip() and not l.startswith("#")]

    enabled = []
    if plugins_path and os.path.exists(plugins_path):
        enabled = [l.strip()[1:] for l in open(plugins_path, encoding="utf-8-sig")
                   if l.strip().startswith("*")]

    ordered = [x.lower() for x in loadorder if x.lower() in OFFICIAL]
    seen = set(ordered)
    for name in enabled:
        low = name.lower()
        if low not in seen:                      # 官方 master 不重复计入
            ordered.append(low)
            seen.add(low)
    return ordered


def build_index(plugins_dir, order):
    """插件名(小写) → (是否轻量, 索引)。

    普通插件占 0..254 的普通槽位；轻量插件（ESL）走 FE 前缀，自成一套
    0..4095 的槽位，且**不占用**普通槽位。所以两者必须分开数，
    否则轻量插件之后的所有普通插件索引都会偏移。
    """
    index, n_normal, n_light = {}, 0, 0
    for low in order:
        light = is_light(plugins_dir.get(low))
        if light is None:
            light = low.endswith(".esl")         # 找不到文件时只按扩展名判断
        if light:
            if n_light <= 4095:
                index[low] = (True, n_light)
            n_light += 1
        else:
            if n_normal <= 0xFE:                 # FE 是轻量专用前缀，普通索引止于 FD
                index[low] = (False, n_normal)
            n_normal += 1
    return index


def main():
    if len(sys.argv) < 5:
        print(__doc__)
        return 2
    wl, prog, out_root, lo_path = sys.argv[1:5]
    search = sys.argv[5].split(";") if len(sys.argv) > 5 else []

    plugins = index_plugins(search)
    pl_path = sys.argv[6] if len(sys.argv) > 6 else None
    order = runtime_order(lo_path, pl_path)
    index = build_index(plugins, order)

    tr = {}
    for line in open(prog, encoding="utf-8"):
        try:
            j = json.loads(line)
            tr[j["text"]] = j["dst"]
        except Exception:
            pass

    per_plugin = collections.defaultdict(list)
    seen = set()
    skipped = collections.Counter()

    for line in open(wl, encoding="utf-8"):
        it = json.loads(line)
        dst = tr.get(it["text"])
        if not dst:
            continue
        if it["sub"] not in SAFE_SUBS:
            skipped["子记录类型不安全"] += 1
            continue
        plugin = it["plugin"]
        slot = index.get(plugin.lower())
        if slot is None:
            skipped["不在加载顺序里 / 索引越界"] += 1
            continue
        light, slot_idx = slot
        local = int(it["formid"], 16) & 0x00FFFFFF
        if light:
            # 轻量插件：FormID = FE | 轻量索引(12 位) | 对象ID(12 位)
            if local > 0xFFF:
                skipped["轻量插件对象ID超过 12 位"] += 1
                continue
            fid = 0xFE000000 | ((slot_idx & 0xFFF) << 12) | local
        else:
            fid = ((slot_idx & 0xFF) << 24) | local
        key = (plugin, local, it["sig"], it["sub"])
        if key in seen:
            continue
        seen.add(key)
        per_plugin[plugin].append({
            "editor_id": "",
            "form_id": "%08X|%s" % (fid & 0xFFFFFFFF, plugin),
            "index": 1,
            "type": "%s %s" % (it["sig"], it["sub"]),
            "original": it["text"],
            "string": dst,
            "status": "TranslationComplete",
        })

    # 写盘前自校验：任何一条不合格就整体中止，绝不产出会让 DSD 崩掉的文件
    bad = [e for arr in per_plugin.values() for e in arr if not FORM_ID.match(e["form_id"])]
    if bad:
        print("❌ 自校验失败：%d 条 form_id 格式不对，已中止" % len(bad))
        for e in bad[:3]:
            print("   ", e["form_id"])
        return 1

    total = 0
    for plugin, entries in sorted(per_plugin.items()):
        d = os.path.join(out_root, plugin)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, plugin + ".json"), "w", encoding="utf-8") as f:
            json.dump(entries, f, ensure_ascii=False, indent=2)
        total += len(entries)
        print("%-46s %4d 条" % (plugin[:44], len(entries)))

    if skipped:
        print("\n已跳过：")
        for k, v in skipped.most_common():
            print("   %-28s %d 条" % (k, v))
    print("\n合计 %d 条，%d 个插件 → %s" % (total, len(per_plugin), out_root))
    return 0


if __name__ == "__main__":
    sys.exit(main())
