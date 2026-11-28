# `.sktr` 二进制翻译库格式

版本 **1**。小端序。全文件 UTF-8。

## 布局

```
┌──────────────────────────────────────────────┐
│ Header  32 字节                              │
├──────────────────────────────────────────────┤
│ Index   capacity × 16 字节（开放寻址表）     │
├──────────────────────────────────────────────┤
│ Blobs   原文\0译文\0 ...（追加写）           │
└──────────────────────────────────────────────┘
```

### Header（32 字节）

| 偏移 | 类型 | 字段 | 说明 |
|---|---|---|---|
| 0x00 | char[4] | magic | `"SKTR"` |
| 0x04 | u16 | version | 当前 `1` |
| 0x06 | u8 | srcLang | 源语言枚举，`0` = 未知/任意 |
| 0x07 | u8 | dstLang | 目标语言枚举 |
| 0x08 | u32 | count | 已用条目数 |
| 0x0C | u32 | capacity | 索引表槽位数（2 的幂） |
| 0x10 | u32 | blobSize | Blobs 区已用字节 |
| 0x14 | u32 | blobCapacity | Blobs 区总容量 |
| 0x18 | u64 | modelTag | 生成该库的模型指纹（FNV-1a of model name） |

### 语言枚举

```c
enum class Lang : uint8_t {
    Any = 0, English = 1, ChineseSimplified = 2, ChineseTraditional = 3,
    Japanese = 4, Korean = 5, Russian = 6, French = 7, German = 8,
    Spanish = 9, Italian = 10, Polish = 11, Portuguese = 12, Other = 255
};
```

### Index 条目（16 字节）

| 偏移 | 类型 | 字段 |
|---|---|---|
| 0x00 | u64 | hash（xxHash64 对**原文 UTF-8 字节**） |
| 0x08 | u32 | offset（相对 Blobs 区起点） |
| 0x0C | u32 | len（原文长度 + 译文长度 + 2 个 \0） |

- `hash == 0` 表示空槽
- `hash == 1` 为墓碑（删除标记）
- 冲突用**线性探测**（步长 1），因为容量取 2 的幂且负载因子 ≤ 0.7

### Blobs 编码

```
[原文 UTF-8][0x00][译文 UTF-8][0x00]
```

查表命中后，在 `offset..offset+len` 内找到第一个 `\0`，其后即为译文起点。

## 为什么不用 JSON

| | JSON | `.sktr` |
|---|---|---|
| 启动耗时（5000 条） | ~35 ms 解析 | 0（mmap） |
| 内存 | 解析后常驻，约 3~4× 原大小 | 直接映射，零拷贝 |
| 增量更新 | 全量重写 | 追加写 |
| 随机查找 | 建哈希表 | O(1) |

## 压实策略

追加写会让 Blobs 区产生空洞。当 `blobSize > blobCapacity × 0.7` 时：

1. 顺序遍历索引表，把存活 blob 前移重排
2. 重建索引表（容量取 `count / 0.7` 向上取 2 的幂）
3. `rename` 临时文件覆盖原文件（原子替换）

## 版本升级

- 读文件时校验 `magic` 与 `version`
- `version` 不匹配 → 拒绝加载并提示，不做隐式迁移
- 需要迁移时由 `tools/db_migrate.py` 显式处理

## 校验和（可选）

`Header` 保留 4 字节（0x1C）用于 CRC32；为 0 表示未启用。
用于社区库下载后完整性检查。
