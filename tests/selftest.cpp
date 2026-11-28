// 自测：不依赖游戏、不依赖 SKSE，验证最容易出错的三块逻辑。
// 构建：cmake --build build-test --config Release
#include "../src/core/IniUtil.h"
#include "../src/core/SktrFile.h"
#include "../src/core/TextUtil.h"

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <Windows.h>

using namespace llmt::core;

static int g_pass = 0, g_fail = 0;

static void Check(bool cond, const char* what, const std::string& detail = {})
{
    if (cond) {
        ++g_pass;
        std::printf("  [ok]   %s\n", what);
    } else {
        ++g_fail;
        std::printf("  [FAIL] %s   %s\n", what, detail.c_str());
    }
}

static std::wstring TempPath(const wchar_t* a_name)
{
    wchar_t buf[MAX_PATH]{};
    ::GetTempPathW(MAX_PATH, buf);
    return std::wstring{ buf } + a_name;
}

static void WriteFile(const std::wstring& a_path, const std::string& a_utf8)
{
    HANDLE h = ::CreateFileW(a_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD n = 0;
    ::WriteFile(h, a_utf8.data(), static_cast<DWORD>(a_utf8.size()), &n, nullptr);
    ::CloseHandle(h);
}

// ---------------------------------------------------------------- 布尔解析
static void TestBool()
{
    std::puts("\n[1] ini 布尔解析（曾经的 bug：GetPrivateProfileIntW 把 true 读成 0）");
    const auto ini = TempPath(L"llmt_selftest.ini");
    WriteFile(ini,
              "[A]\nEnabled = true\nDisabled = false\nOne = 1\nZero = 0\n"
              "Yes = YES\nOn = on\nWeird = maybe\nEmpty =\n");
    Check(IniGetBool(ini, L"A", L"Enabled", false)  == true,  "Enabled = true  → true");
    Check(IniGetBool(ini, L"A", L"Disabled", true)  == false, "Disabled = false → false");
    Check(IniGetBool(ini, L"A", L"One", false)      == true,  "One = 1 → true");
    Check(IniGetBool(ini, L"A", L"Zero", true)      == false, "Zero = 0 → false");
    Check(IniGetBool(ini, L"A", L"Yes", false)      == true,  "Yes = YES → true");
    Check(IniGetBool(ini, L"A", L"On", false)       == true,  "On = on → true");
    Check(IniGetBool(ini, L"A", L"Weird", true)     == false, "Weird = maybe → false（非真值）");
    Check(IniGetBool(ini, L"A", L"Empty", true)     == true,  "Empty → 用默认值 true");
    Check(IniGetBool(ini, L"A", L"Missing", true)   == true,  "键不存在 → 用默认值");
    ::DeleteFileW(ini.c_str());
}

// ---------------------------------------------------------------- 路径解析
static void TestPath()
{
    std::puts("\n[2] ini 路径解析（曾经的 bug：相对路径按游戏根目录解析）");
    Check(ResolveDataPath(L"SKSE\\Plugins\\x.sktr") == L"Data\\SKSE\\Plugins\\x.sktr",
          "SKSE\\Plugins\\x.sktr → Data\\SKSE\\Plugins\\x.sktr");
    Check(ResolveDataPath(L"\\SKSE\\a.tsv") == L"Data\\SKSE\\a.tsv", "前导反斜杠被去掉");
    Check(ResolveDataPath(L"Data\\SKSE\\a.tsv") == L"Data\\SKSE\\a.tsv", "已带 Data\\ 前缀不改");
    Check(ResolveDataPath(L"C:\\games\\a.sktr") == L"C:\\games\\a.sktr", "绝对路径不改");
    Check(ResolveDataPath(L"") == L"", "空字符串返回空");
}

// ---------------------------------------------------------------- .sktr 查表
static void BuildSktr(const std::wstring& a_path,
                      const std::vector<std::pair<std::string, std::string>>& a_pairs)
{
    size_t cap = 8;
    while (cap < a_pairs.size() / 0.7 + 1) cap <<= 1;

    std::vector<SktrIndex> table(cap, SktrIndex{ 0, 0, 0 });
    std::string blobs;
    for (auto& [src, dst] : a_pairs) {
        const size_t off = blobs.size();
        blobs += src; blobs.push_back('\0');
        blobs += dst; blobs.push_back('\0');
        const uint64_t h = Fnv1a64(src);
        size_t i = h & (cap - 1);
        while (table[i].hash != 0) i = (i + 1) & (cap - 1);
        table[i] = SktrIndex{ h, static_cast<uint32_t>(off), static_cast<uint32_t>(src.size() + dst.size() + 2) };
    }
    size_t blobCap = 1;
    while (blobCap < blobs.size()) blobCap <<= 1;
    blobs.resize(blobCap, '\0');

    SktrHeader hdr{};
    std::memcpy(hdr.magic, "SKTR", 4);
    hdr.version = 1; hdr.srcLang = 1; hdr.dstLang = 2;
    hdr.count = static_cast<uint32_t>(a_pairs.size());
    hdr.capacity = static_cast<uint32_t>(cap);
    hdr.blobSize = static_cast<uint32_t>(blobs.size());
    hdr.blobCapacity = static_cast<uint32_t>(blobCap);

    HANDLE f = ::CreateFileW(a_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD n = 0;
    ::WriteFile(f, &hdr, sizeof(hdr), &n, nullptr);
    ::WriteFile(f, table.data(), static_cast<DWORD>(table.size() * sizeof(SktrIndex)), &n, nullptr);
    ::WriteFile(f, blobs.data(), static_cast<DWORD>(blobs.size()), &n, nullptr);
    ::CloseHandle(f);
}

static void TestSktr()
{
    std::puts("\n[3] .sktr 查表（布局/hash 必须与 tools/make_db.py 一致）");
    const auto path = TempPath(L"llmt_selftest.sktr");
    std::vector<std::pair<std::string, std::string>> pairs = {
        { "Device Difficulty", "装置难度" },
        { "Consume Keys", "消耗钥匙" },
        { "贞操带（铁制）", "贞操带（铁制）" },
        { "A very long description that is definitely longer than sixty four bytes to test blobs", "一段很长的描述文本" },
    };
    BuildSktr(path, pairs);

    SktrFile db;
    Check(db.Open(path), "打开 .sktr");
    Check(db.Count() == pairs.size(), "条目数正确", std::to_string(db.Count()));
    Check(db.Capacity() >= pairs.size(), "容量 >= 条目数");
    for (auto& [src, dst] : pairs) {
        const auto got = db.Lookup(src);
        Check(std::string(got) == dst, ("查表: " + src.substr(0, 28)).c_str(), std::string(got));
    }
    Check(db.Lookup("不存在的键").empty(), "未命中返回空");
    db.Close();
    Check(!db.Open(TempPath(L"llmt_not_exist.sktr")), "文件不存在时 Open 返回 false");
    ::DeleteFileW(path.c_str());
}

static void TestText()
{
    std::puts("\n[4] ASCII 判定（本地化名称必须跳过改名）");
    Check(IsAscii("Iron Sword") == true,  "Iron Sword → 是 ASCII");
    Check(IsAscii("铁剑") == false,        "铁剑 → 非 ASCII（应跳过）");
    Check(IsAscii("Iron Sword 铁剑") == false, "混合 → 非 ASCII");
    Check(IsAscii("") == true,             "空串 → ASCII");
    Check(TrimView("  Iron Sword  ") == "Iron Sword", "去首尾空白");
}

int main()
{
    std::puts("======== LLMTranslator 自测 ========");
    TestBool();
    TestPath();
    TestSktr();
    TestText();
    std::printf("\n======== 通过 %d，失败 %d ========\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
