# -*- coding: utf-8 -*-
"""把 JSONL（{src, dst} 每行一条）编译成 .sktr 二进制翻译库。

用法:
    python make_db.py <input.jsonl> <output.sktr> [--src en] [--dst zh-CN]

JSONL 样例:
    {"src": "Device Difficulty", "dst": "装置难度"}
"""
import sys, json, struct, hashlib, argparse, os

MAGIC = b'SKTR'
VERSION = 1

LANGS = {
    'any': 0, 'en': 1, 'zh-CN': 2, 'zh-TW': 3, 'ja': 4, 'ko': 5,
    'ru': 6, 'fr': 7, 'de': 8, 'es': 9, 'it': 10, 'pl': 11, 'pt-BR': 12,
}


def fnv1a64(data: bytes) -> int:
    """FNV-1a 64 位，与 src/Cache.cpp 中的 Cache::Hash 完全一致。
    注意：返回 0 或 1 会被当作空槽/墓碑，故映射到 2 起。"""
    h = 1469598103934665603
    for b in data:
        h ^= b
        h = (h * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return h if h > 1 else 2


def load_jsonl(path):
    out = {}
    with open(path, encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            try:
                j = json.loads(line)
            except Exception:
                continue
            s, d = j.get('src', ''), j.get('dst', '')
            if s and d and s != d:
                out.setdefault(s, d)
    return out


def build(pairs, src_lang, dst_lang, model_tag=0):
    count = len(pairs)
    cap = 8
    while cap < max(8, int(count / 0.7) + 1):
        cap <<= 1

    blobs = bytearray()
    table = [(0, 0, 0)] * cap     # (hash, offset, len)
    used = 0

    for s, d in pairs.items():
        sb, db = s.encode('utf-8'), d.encode('utf-8')
        rec = sb + b'\x00' + db + b'\x00'
        off = len(blobs)
        blobs += rec
        h = fnv1a64(sb)
        i = h & (cap - 1)
        while table[i][0] not in (0, 1):
            i = (i + 1) & (cap - 1)
        table[i] = (h, off, len(rec))
        used += 1

    blob_cap = 1
    while blob_cap < len(blobs):
        blob_cap <<= 1

    hdr = struct.pack('<4sHBBIIIIQ',
                      MAGIC, VERSION,
                      LANGS.get(src_lang, 0), LANGS.get(dst_lang, 0),
                      used, cap, len(blobs), blob_cap, model_tag)
    hdr += b'\x00' * (32 - len(hdr))          # 保留 CRC 字段

    idx = b''.join(struct.pack('<QII', *e) for e in table)
    blobs += b'\x00' * (blob_cap - len(blobs))
    return hdr + idx + bytes(blobs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('input')
    ap.add_argument('output')
    ap.add_argument('--src', default='en')
    ap.add_argument('--dst', default='zh-CN')
    a = ap.parse_args()
    pairs = load_jsonl(a.input)
    data = build(pairs, a.src, a.dst)
    os.makedirs(os.path.dirname(os.path.abspath(a.output)), exist_ok=True)
    open(a.output, 'wb').write(data)
    print(f'{len(pairs)} 条 → {a.output}  ({len(data)//1024} KB)')


if __name__ == '__main__':
    main()
