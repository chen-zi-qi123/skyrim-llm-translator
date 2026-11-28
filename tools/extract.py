# -*- coding: utf-8 -*-
"""从 Skyrim 插件里提取「可翻译文本」，输出 JSONL。

每条记录带上 记录类型 / 子记录 / FormID，便于后续：
  - 生成 DSD 配置（需要 form_id + type）
  - 人工校对（知道文本出自哪条记录）

用法:
    python extract.py <插件路径> [输出.jsonl]

输出样例:
    {"plugin":"sanguinesDebauchery.esp","sig":"ARMO","sub":"FULL",
     "formid":"0A4BA5","text":"Black Leather Harness"}
"""
import os
import sys
import json
import struct
import zlib

# (记录类型, 子记录) 白名单 —— 同一个签名在不同记录里含义可能完全不同
#   RNAM: INFO=对话文本   NPC_=种族 FormID（二进制）
#   NNAM: MESG=按钮文本   其它多为二进制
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

NAME_RECORDS = {
    b"ARMO", b"WEAP", b"BOOK", b"MISC", b"CONT", b"ACTI", b"FLOR", b"FURN",
    b"LIGH", b"AMMO", b"ALCH", b"INGR", b"SLGM", b"SPEL", b"NPC_", b"RACE",
    b"CELL", b"WRLD", b"KYWD", b"MGEF", b"FACT", b"QUST", b"DOOR", b"CLAS",
    b"LCTN", b"FLST", b"SCRL", b"ENCH", b"PROJ", b"EXPL", b"INFO",
}


def is_text_sub(rec_sig: bytes, sub_sig: bytes) -> bool:
    if sub_sig not in TEXT_SUBS:
        return False
    allowed = TEXT_SUBS[sub_sig]
    if allowed is None:
        return rec_sig in NAME_RECORDS
    return rec_sig in allowed


def walk(data):
    def rec(i, end, out):
        while i + 24 <= end:
            sig = data[i:i+4]
            size = struct.unpack_from("<I", data, i+4)[0]
            if sig == b"GRUP":
                rec(i+24, i+size, out)
                i += size
            else:
                out.append((i, sig, size))
                i += 24 + size
    header = struct.unpack_from("<I", data, 4)[0]
    out = []
    rec(24 + header, len(data), out)
    return out


def extract(plugin_path):
    data = open(plugin_path, "rb").read()
    if data[:4] != b"TES4":
        raise ValueError("不是 TES4 插件")
    name = os.path.basename(plugin_path)
    rows = []
    seen = set()
    for off, sig, size in walk(data):
        flags = struct.unpack_from("<I", data, off + 8)[0]
        body = data[off+24:off+24+size]
        if flags & 0x00040000:                     # 压缩记录
            try:
                body = zlib.decompress(body[4:])
            except Exception:
                continue
        fid = struct.unpack_from("<I", data, off + 12)[0] & 0x00FFFFFF
        j = 0
        while j + 6 <= len(body):
            ss = body[j:j+4]
            ln = struct.unpack_from("<H", body, j+4)[0]
            j += 6
            if j + ln > len(body):
                break
            if is_text_sub(sig, ss):
                raw = body[j:j+ln].split(b"\x00")[0]
                try:
                    text = raw.decode("utf-8")
                except Exception:
                    text = raw.decode("latin-1")
                text = text.strip()
                if text and (fid, sig, ss) not in seen:
                    seen.add((fid, sig, ss))
                    rows.append({
                        "plugin": name,
                        "sig": sig.decode("latin-1"),
                        "sub": ss.decode("latin-1"),
                        "formid": "%06X" % fid,
                        "text": text,
                    })
            j += ln
    return rows


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    plugin = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.splitext(plugin)[0] + ".jsonl"
    rows = extract(plugin)
    with open(out, "w", encoding="utf-8") as f:
        for r in rows:
            f.write(json.dumps(r, ensure_ascii=False) + "\n")
    print("%s: %d 条 → %s" % (os.path.basename(plugin), len(rows), out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
