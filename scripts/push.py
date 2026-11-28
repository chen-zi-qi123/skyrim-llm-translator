# -*- coding: utf-8 -*-
"""安全推送脚本：预检 → 确认 → 推送。

token 来源（按优先级，都不会被提交）:
    1) 环境变量 GITHUB_TOKEN
    2) 仓库根目录 .env 中的一行 GITHUB_TOKEN=...（.env 已在 .gitignore）
    两者都没有时只提交到本地，不推送。

用法:
    python scripts/push.py                 # 交互确认
    python scripts/push.py --yes           # 跳过确认
    python scripts/push.py --build         # 推送前先本地编译一次
    python scripts/push.py --dry-run       # 只跑预检，不提交不推送

预检项:
    1. 待提交/未跟踪文件概览
    2. 密钥扫描（PAT / AWS / 私钥 / passwd 赋值）
    3. 大文件检查（> 5 MB）
    4. .gitignore 是否覆盖产物目录
    5. 是否误把 build/ vcpkg_installed/ extern/ 加进来
    6. （--build）本地 CMake 构建
"""
import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

SECRET_PATTERNS = {
    "GitHub classic PAT": re.compile(r"ghp_[A-Za-z0-9]{30,}"),
    "GitHub fine-grained PAT": re.compile(r"github_pat_[A-Za-z0-9_]{50,}"),
    "GitHub OAuth": re.compile(r"gho_[A-Za-z0-9]{30,}"),
    "AWS Access Key": re.compile(r"AKIA[0-9A-Z]{16}"),
    "Private Key": re.compile(r"-----BEGIN (RSA|OPENSSH|EC|PRIVATE)"),
    "Slack token": re.compile(r"xox[baprs]-[A-Za-z0-9-]{10,}"),
    "password/key 赋值": re.compile(
        r"(?i)\b(api[_-]?key|secret|password|passwd|token)\b\s*[=:]\s*[\"'][^\"']{12,}[\"']"),
}

MAX_SIZE = 5 * 1024 * 1024
SIZE_EXEMPT = ()              # 仓库不含翻译数据，无需豁免
MUST_IGNORE = ("build/", "vcpkg_installed/", "extern/CommonLibSSE-NG/", "__pycache__/")
FORBIDDEN_TRACKED = ("build/", "vcpkg_installed/", "extern/CommonLibSSE-NG/")


def load_token():
    """环境变量优先，其次仓库根目录 .env。两者都不落进版本控制。"""
    tok = os.environ.get("GITHUB_TOKEN", "").strip()
    if tok:
        return tok
    env_file = ROOT / ".env"
    if env_file.is_file():
        for line in env_file.read_text(encoding="utf-8", errors="ignore").splitlines():
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            k, v = line.split("=", 1)
            if k.strip() in ("GITHUB_TOKEN", "GH_TOKEN"):
                return v.strip().strip('"').strip("'")
    return ""


def git(*args, check=False):
    r = subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True)
    if check and r.returncode != 0:
        print(r.stdout, r.stderr)
        sys.exit(1)
    return r


def stage_all():
    git("add", "-A")


def staged_files():
    out = git("diff", "--cached", "--name-only", "--diff-filter=ACMR").stdout
    return [f for f in out.splitlines() if f.strip()]


def candidate_files():
    """dry-run 用：未暂存时从 git status 取候选文件。"""
    out = git("status", "--porcelain").stdout
    files = []
    for line in out.splitlines():
        if len(line) < 4:
            continue
        f = line[3:].strip().strip('"')
        if " -> " in f:            # 重命名
            f = f.split(" -> ")[-1]
        p = ROOT / f
        if p.is_dir():             # 未跟踪目录 → 展开成文件
            files.extend(str(x.relative_to(ROOT)).replace("\\", "/")
                         for x in p.rglob("*") if x.is_file())
        else:
            files.append(f)
    return files


def tracked_files():
    return [f for f in git("ls-files").stdout.splitlines() if f.strip()]


def scan_secrets(files):
    problems = []
    for f in files:
        p = ROOT / f
        if not p.is_file() or p.stat().st_size > 3 * 1024 * 1024:
            continue
        try:
            text = p.read_text(encoding="utf-8", errors="ignore")
        except Exception:
            continue
        for name, rx in SECRET_PATTERNS.items():
            for m in rx.finditer(text):
                frag = m.group()
                masked = frag[:8] + "***" + frag[-4:] if len(frag) > 14 else frag[:6] + "***"
                problems.append(f"{f}: {name} → {masked}")
    return problems


def check_sizes(files):
    problems = []
    for f in files:
        p = ROOT / f
        if not p.is_file():
            continue
        size = p.stat().st_size
        if size > MAX_SIZE and not any(f.startswith(x) for x in SIZE_EXEMPT):
            problems.append(f"{f}: {size / 1048576:.1f} MB 超过 {MAX_SIZE / 1048576:.0f} MB 限制")
    return problems


def check_gitignore():
    text = (ROOT / ".gitignore").read_text(encoding="utf-8") if (ROOT / ".gitignore").exists() else ""
    missing = [x for x in MUST_IGNORE if x not in text]
    return [f".gitignore 缺少规则: {m}" for m in missing]


def check_forbidden_tracked():
    return [f"不应被跟踪: {f}" for f in tracked_files()
            if any(f.startswith(x) for x in FORBIDDEN_TRACKED)]


def local_build():
    print("\n[build] 本地编译检查…")
    env = os.environ.copy()
    r = subprocess.run(
        ["cmake", "--build", "build", "--config", "Release", "--parallel"],
        cwd=ROOT, capture_output=True, text=True, env=env)
    tail = (r.stdout or "")[-600:] + (r.stderr or "")[-400:]
    ok = r.returncode == 0
    print("[build] " + ("通过" if ok else "失败"))
    if not ok:
        print(tail)
    return ok


def main():
    args = sys.argv[1:]
    assume_yes = "--yes" in args
    dry = "--dry-run" in args
    do_build = "--build" in args

    print("=" * 60)
    print("预检")
    print("=" * 60)

    if not dry:
        stage_all()

    files = staged_files()
    if dry and not files:
        files = candidate_files()
    if not files:
        print("没有待提交的改动。")
        return 0

    print(f"待提交 {len(files)} 个文件：")
    for f in files[:25]:
        print("   ", f)
    if len(files) > 25:
        print(f"    … 还有 {len(files) - 25} 个")

    problems = []
    problems += [f"[密钥] {p}" for p in scan_secrets(files)]
    problems += [f"[体积] {p}" for p in check_sizes(files)]
    problems += [f"[忽略] {p}" for p in check_gitignore()]
    problems += [f"[跟踪] {p}" for p in check_forbidden_tracked()]

    if problems:
        print("\n❌ 预检未通过：")
        for p in problems:
            print("   ", p)
        print("\n已中止。请处理后重试。")
        return 1

    print("\n✅ 预检通过（密钥/体积/忽略规则/跟踪路径）")

    # 显示变更摘要
    stat = git("diff", "--cached", "--stat").stdout.strip()
    if stat:
        print("\n变更摘要：")
        print(stat[-1500:])

    if dry:
        print("\n(--dry-run) 到此为止，未提交、未推送。")
        return 0

    if do_build and not local_build():
        print("\n❌ 本地编译未通过，已中止。")
        return 1

    if not assume_yes:
        print("\n确认提交并推送？[y/N] ", end="")
        if input().strip().lower() not in ("y", "yes"):
            print("已取消。")
            return 1

    msg = sys.argv[sys.argv.index("--message") + 1] if "--message" in sys.argv else None
    if not msg:
        msg = input("提交信息: ").strip()
    if not msg:
        print("必须提供提交信息。")
        return 1
    r = git("commit", "-m", msg)
    print(r.stdout.strip() or r.stderr.strip())

    token = load_token()
    if not token:
        print("\n未找到 token（环境变量 GITHUB_TOKEN 或根目录 .env），跳过推送。")
        return 0

    remote = git("remote", "get-url", "origin").stdout.strip()
    # 从 clean URL 推导出带 token 的一次性 URL，且不落盘
    m = re.match(r"https://github\.com/([^/]+/[^/]+?)(\.git)?$", remote)
    if not m:
        print(f"remote 不是标准 GitHub HTTPS 地址：{remote}")
        return 1
    slug = m.group(1)
    push_url = f"https://x-access-token:{token}@github.com/{slug}.git"

    print("\n推送中…")
    return push_with_fallback(push_url, token)


def push_with_fallback(push_url, token):
    """GitHub 在某些网络下会间歇性 reset / 空响应，这里按顺序尝试：
       直连 → 本地代理 127.0.0.1:7897 → 代理且跳过证书校验。
       代理可用性取决于使用者机器，不存在时该步会快速失败。"""
    proxy = "http://127.0.0.1:7897"
    attempts = [
        ([], "直连"),
        (["-c", f"http.proxy={proxy}"], f"代理 {proxy}"),
        (["-c", f"http.proxy={proxy}", "-c", "http.sslVerify=false"], "代理 + 跳过证书校验"),
        ([], "直连重试"),
    ]
    for extra, label in attempts:
        r = subprocess.run(["git", *extra, "push", push_url, "HEAD"],
                           cwd=ROOT, capture_output=True, text=True)
        out = (r.stdout + r.stderr).replace(token, "***").strip()
        if r.returncode == 0:
            print(f"[{label}] 成功")
            print(out[-400:])
            return 0
        tail = out.splitlines()[-1][:120] if out else "(无输出)"
        print(f"[{label}] 失败: {tail}")
        time.sleep(2)
    print("\n所有网络路径都失败：请检查网络/代理，或稍后重试 `git push`（提交已在本地）。")
    return 1


if __name__ == "__main__":
    sys.exit(main())
