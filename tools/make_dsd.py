# -*- coding: utf-8 -*-
"""把翻译表导出成 Dynamic String Distributor (DSD) 的 JSON 配置。

为什么用 DSD 格式而不是自建运行时改名：
  DSD 按「插件 + 本地 FormID + 子记录类型」定位，能正确处理本地化插件
  （原版 Skyrim.esm / DLC 的物品名存的是字符串 ID，不能直接改写内存指针），
  并且已经是中文模组圈的事实标准。

用法:
    python make_dsd.py <插件路径> <翻译表.json> <输出目录> [加载索引]
"""
import os
import sys
import json
import struct
import zlib

# 只有这些 (记录, 子记录) 组合是文本；其余是二进制（如 NPC_ 的 RNAM 是种族 FormID）
TEXT_SUBS = {
    b"FULL": None,
    b"DESC": {b"BOOK", b"MESG", b"SPEL", b"MGEF", b"QUST", b"LSCR", b"PERK", b"RACE"},
    b"ITXT": {b"MESG"},
    b"NNAM": {b"MESG"},
    b"CNAM": {b"QUST"},
    b"NAM1": {b"INFO"},
    b"RNAM": {b"INFO"},
    b"DATA": {b"GMST"},
    b"BPTN": {b"BPTD"},
}

# 允许导出 FULL 的记录类型（DSD 的 type 就是 "<SIG> FULL"）
NAME_RECORDS = {
    b"ARMO", b"WEAP", b"BOOK", b"MISC", b"CONT", b"ACTI", b"FLOR", b"FURN",
    b"LIGH", b"AMMO", b"ALCH", b"INGR", b"SLGM", b"SPEL", b"NPC_", b"RACE",
    b"CELL", b"WRLD", b"KYWD", b"MGEF", b"FACT", b"QUST", b"DOOR", b"CLAS",
    b"LCTN", b"FLST", b"SCRL", b"ENCH", b"PROJ", b"EXPL",
}


def walk(d):
    def rec(i, e, out):
        while i + 24 <= e:
            sig = d[i:i+4]
            size = struct.unpack_from("<I", d, i+4)[0]
            if sig == b"GRUP":
                rec(i+24, i+size, out)
                i += size
            else:
                out.append((i, sig, size))
                i += 24 + size
    sz = struct.unpack_from("<I", d, 4)[0]
    out = []
    rec(24+sz, len(d), out)
    return out


def is_text_sub(rec_sig, sub_sig):
    if sub_sig not in TEXT_SUBS:
        return False
    allowed = TEXT_SUBS[sub_sig]
    if allowed is None:
        return rec_sig in NAME_RECORDS
    return rec_sig in allowed


def plugin_flags(path):
    d = open(path, "rb").read(24)
    fv = struct.unpack_from("<H", d, 20)[0]
    flags = struct.unpack_from("<I", d, 8)[0]
    return fv, flags


def extract_entries(plugin_path, tr, load_index):
    data = open(plugin_path, "rb").read()
    fname = os.path.basename(plugin_path)
    entries = []
    seen = set()
    for off, sig, size in walk(data):
        flags = struct.unpack_from("<I", data, off+8)[0]
        body = data[off+24:off+24+size]
        if flags & 0x00040000:
            try:
                body = zlib.decompress(body[4:])
            except Exception:
                continue
        fid = struct.unpack_from("<I", data, off+12)[0]
        j = 0
        while j + 6 <= len(body):
            ss = body[j:j+4]
            L = struct.unpack_from("<H", body, j+4)[0]
            j += 6
            if j + L > len(body):
                break
            if is_text_sub(sig, ss):
                raw = body[j:j+L].split(b"\x00")[0]
                try:
                    original = raw.decode("utf-8")
                except Exception:
                    original = raw.decode("latin-1")
                original = original.strip()
                translated = tr.get(original)
                if translated and translated.strip() and translated != original:
                    local_id = fid & 0x00FFFFFF
                    key = (local_id, sig + b" " + ss)
                    if key in seen:
                        j += L
                        continue
                    seen.add(key)
                    entries.append({
                        "editor_id": "",
                        "form_id": "%08X|%s" % ((load_index << 24) | local_id, fname),
                        "index": 1,
                        "type": "%s %s" % (sig.decode("latin-1"), ss.decode("latin-1")),
                        "original": original,
                        "string": translated.strip(),
                        "status": "TranslationComplete",
                    })
            j += L
    return entries


def main():
    plugin_path = sys.argv[1]
    tr_path = sys.argv[2]
    out_root = sys.argv[3]
    load_index = int(sys.argv[4], 0) if len(sys.argv) > 4 else 0

    tr = json.load(open(tr_path, encoding="utf-8"))
    fst, flags = plugin_flags(plugin_path)
    entries = extract_entries(plugin_path, tr, load_index)

    fname = os.path.basename(plugin_path)
    out_dir = os.path.join(out_root, fname)
    os.makedirs(out_dir, exist_ok=True)
    out_file = os.path.join(out_dir, fname + ".json")
    with open(out_file, "w", encoding="utf-8") as f:
        json.dump(entries, f, ensure_ascii=False, indent=2)
    print("%-46s %4d 条  fv=%d  →  %s" % (fname, len(entries), fst, out_file))


if __name__ == "__main__":
    main()
