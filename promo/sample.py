"""Build the four-file TAT Native thread example with reproducible ZIP metadata."""

import argparse
from pathlib import Path
from zipfile import ZipFile, ZipInfo


EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
README = """TAT Native  |  跟踪出错的线程

9 行日志 → 5 条 ERROR → 2 条与目标线程相关的错误

1. 将 thread.txt 和 thread.tat 一起拖进 TAT Native。
   第 2 行启动线程 18，第 6 行切到线程 27。默认跟随最近一次启动，
   所以只显示第 5、8 行。第 4 行的 182 是另一个线程。

2. 用「文件」菜单中的「载入规则」打开 thread-locked.tat。
   这次锁定首次启动的线程 18，只显示第 5、7 行。

3. 切换「只看命中」即可对照原文。
   Windows / Linux 按 Ctrl+H，macOS 按 ⌘⌥F。

双击第一条规则可查看「锁定首次命中」。它从 START 行捕获线程号，
第二条规则用 ${tid} 引用这个值，筛出同一线程的 ERROR。
"""


def build(output: Path) -> None:
    if output.suffix.lower() != ".zip":
        raise ValueError("请指定输出 .zip 文件")
    log = (EXAMPLES / "thread.txt").read_bytes()
    rules = (EXAMPLES / "thread.tat").read_bytes()
    setting = b'nativeLockFirst="n"'
    if rules.count(setting) != 1:
        raise ValueError("thread.tat 应仅有一条未锁定的绑定规则")
    locked = rules.replace(setting, b'nativeLockFirst="y"')
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "w") as archive:
        for name, data in (
            ("thread.txt", log),
            ("thread.tat", rules),
            ("thread-locked.tat", locked),
            ("README.txt", README.encode("utf-8")),
        ):
            # Fixed epoch and permissions. Stored entries avoid zlib version differences.
            entry = ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            entry.create_system = 3
            entry.external_attr = 0o100644 << 16
            archive.writestr(entry, data)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="destination .zip path")
    build(parser.parse_args().output)
