# TAT Native

**从千万行日志中锁定关键线程。** TAT Native 是一款用 C++20 和 Qt 6 Widgets 编写的本地日志分析工具，支持 Windows、macOS 和 Linux。可以与 TextAnalysisTool.NET 分组版并存，程序本身不修改文件关联。

[交互体验](https://172.104.77.177/#demo) · [观看 40 秒演示](https://172.104.77.177/assets/tat-native.mp4) · [下载桌面版](https://172.104.77.177/#download) · [示例日志与规则](https://172.104.77.177/downloads/thread-example.zip)

![TAT Native 左侧保留两条关键错误，右侧显示完整上下文，下方按组管理规则](promo/preview.webp)

用普通文本、PCRE2、POSIX ERE 或 POSIX BRE 查找。要让后一条规则引用前一条捕获的线程号、任务 ID 或其他字段，试试下面的[线程示例](#用线程号关联后续日志)。

## 打开日志

Windows 解压后运行 `TatNative.exe`。Ubuntu 24.04 x86-64 的二进制包使用系统运行库，可运行 `sudo apt install libqt6widgets6t64 libicu74 libpcre2-8-0 qt6-qpa-plugins` 安装依赖。桌面程序需要图形环境。

macOS 26 的 Apple 芯片版解压后运行 `TatNative.app`，也可以放入个人「应用程序」目录。应用包内有运行库、示例和命令行工具 `Contents/MacOS/tat-bench`。在 Finder 中用「打开方式」选择 TAT Native 可载入日志和规则。包使用本机 ad-hoc 签名，未做 Apple 公证。

支持把一个日志和多份 `.tat` 同时拖进窗口，或按 Ctrl+O 打开文件、Ctrl+L 载入规则。按 Ctrl+V 可以直接查看剪贴板文本。命令行支持旧式 `/Filters:文件名`，可重复传入 `--filters` 或直接列出多份 `.tat`，按参数顺序合并。

```text
TatNative examples/thread.txt --filters examples/thread.tat
TatNative application.log --encoding GB18030 --ansi
TatNative application.log --no-ansi
```

## 用线程号关联后续日志

从「帮助」菜单选择「在新窗口中查看线程追踪示例」，也可打开包内的 [示例日志](examples/thread.txt) 和 [配套规则](examples/thread.tat)。初始结果只显示第 5 和第 8 行。前者是线程 18 的错误，后者是线程 27 的错误。第 4 行属于线程 182，第 7 行属于已切走的线程 18。

1. 新增 PCRE2 规则 `START tid=(\d+)`。变量名填 `tid`，捕获组填 `1`，勾选「仅赋值」。捕获组 0 取整段匹配。
2. 在后面的规则中用 `\btid=${tid}\b.*ERROR` 匹配同一线程的错误。变量也能用于普通文本、排除规则及下一级捕获。值按原文插入，正则中的特殊字符会转义。为字段加合适的边界可避免线程 18 误中 182。
3. 要追踪该线程的所有记录，停用第 2 条，启用第 3 条。若只想跟随首次启动的线程，编辑第 1 条并勾选「锁定首次命中」。示例中仅启用前两条并锁定后，命中第 5 和第 7 行。

按日志原始行序、同一行按规则序号执行，当前行捕获后即可供后面的规则使用。默认取最近一次非空捕获，变量尚无值时跳过引用它的规则。父变量变更后，未锁定的派生变量需重新捕获。每次重新应用规则都从文件开头计算。定义变量的规则应排在引用之前并保持启用。变量功能用于下方的过滤规则，顶部查找框可通过「转规则」进入编辑。

## 显示与过滤

- 点 **自动换行**（Alt+Z）让长行适应窗口宽度，设置会保留到下次启动。原文和对照区分别按各自宽度排版。续行沿用同一原始行号，选中、标记、复制、过滤和导出仍按原始行处理。
- 点 **Markdown**（Ctrl+Alt+M）全宽预览，再点 **对照**（F6）并排查看原文。可以预览普通文件、压缩包里的文件或粘贴的文本。在「视图」勾选「打开 .md 和 .markdown 时自动预览」后，新打开的 Markdown 文件会直接显示预览。两个开关初始均关闭。
- Markdown 支持标题、强调、列表、引用、表格和代码块。正文按窗口宽度排版，代码块跟随「自动换行」。预览中可以选取文字复制。查找会定位到原文并打开对照，导出使用原文。勾选「只看命中」时仅渲染过滤后的行。
- 预览中单击链接即可跳转。Markdown 文档继续以预览方式打开，日志、CSV 和源码以文本打开，行号链接如 `run.log#L42` 可定位到原始行。点击「返回」或按 Alt+← 回到上一处。标题链接如 `#检查-结果` 可在当前预览段内跳转。
- 相对路径以当前文件所在目录为准，支持中文、空格和 `../`。压缩包中的链接只能访问同一包内的文件。鼠标悬停时状态栏显示目标地址。
- HTTP 和 HTTPS 链接交给默认浏览器，常见图片链接交给系统查看器。预览不自动加载外部图片或 HTML，单击 HTML 文件链接会先询问是否信任该页面。打开压缩包内的图片或 HTML 时只临时解压所选附件，关闭窗口时清理。引用其他包内资源的 HTML 页面请先完整解压。
- 大文档按每段最多 5000 行、512 KiB 分段显示，可用「上一段」「下一段」切换。跨段的表格或代码块可能分开显示，超出单段上限的单行仅预览开头。
- 自动识别 UTF-8、带 BOM 的 UTF-16 和 UTF-32。无 BOM 且不符合 UTF-8 时尝试 GB18030。可手选 UTF-8、GB18030、GBK、Big5、UTF-16/32 大小端、Windows-1252、ISO-8859-1、Shift JIS、EUC-KR。状态栏显示实际使用的编码和遇到的替换字符数。
- 初次启动默认解析 ANSI SGR，包括基础色、亮色、256 色、真彩色、粗体、斜体、下划线、删除线与反色。状态栏「ANSI 着色」只影响当前窗口，视图菜单「启动时默认启用 ANSI 着色」保存启动偏好。切换时重新读取文件。开启时在正文中搜索、复制、导出，关闭后保留原控制码。其他终端控制序列按原文保留。
- 视图菜单「默认日志字体」保存全局字体、字号和字形。双击规则可设置独立字体、文字颜色和背景色。多条包含规则命中同一行时，首条有样式的规则生效。ANSI 局部样式覆盖对应字段，查找高亮标出具体片段。
- 规则字号默认选「相对」，填 0 跟随默认字号，填 2 比默认大 2 pt，填 -1 比默认小 1 pt。「绝对」使用指定字号，修改默认字体时保持不变。旧规则未设字号时跟随默认字号，已明确指定字号时按绝对值读取。切换模式会自动换算数值，保留当前字号。
- 分组勾选控制整组。新增规则时可以输入新组名。包含规则取并集，再减去排除项。只有排除规则时从全部行中排除。右侧数字统计每条启用规则的命中行数，包含后来被排除的行。
- 旧版 XML 保留原始顺序、组名、前景和背景等属性。默认用 PCRE2 处理旧正则，.NET 特有的正则构造需要单独检查。POSIX 方言、字体、变量通过 `native*` 扩展属性保存。建议 F12 另存为新文件，避免旧软件再次保存时丢失扩展。旧版 .NET 插件不能直接加载。

## 打开压缩日志

用 **Ctrl+O** 选择压缩包，或将它拖进窗口。输入文件名或包内路径的一部分，按回车、双击或右键打开。用 **文件 → 从当前压缩包另选文件** 切换，按 **F5** 重读当前文件。最近日志和按文件名自动载入规则也适用于包内日志。

- 可浏览 ZIP/ZIP64、7z、RAR（含 RAR5）和 TAR。
- 压缩的 TAR 支持 `.tar.gz` / `.tgz`、`.tar.bz2` / `.tbz` / `.tbz2`、`.tar.xz` / `.txz`、`.tar.zst` / `.tzst`、`.tar.lz4` / `.tlz4`。
- 单独压缩的日志（如 `app.log.gz`）直接显示正文，支持 `.gz`、`.bz2`、`.xz`、`.zst` 和 `.lz4`。

Windows 资源管理器的压缩文件夹使用自己的右键菜单。安装右键扩展后，可对外层压缩包选择「用 TAT Native 打开」。若资源管理器提供包内路径，也可复制包内单个文件，在日志区按 Ctrl+V。

解压在内存中完成，单个文件解压后最大 2 GiB。ZIP 可直接定位文件。压缩的 TAR 和固实压缩包可能需要顺序读取，列出文件或打开靠后的日志会慢一些。加密、分卷、嵌套压缩包和超过上限的日志请先单独解压。

## 载入多份规则

- 按 **Ctrl+L** 多选 `.tat`，用「上移」「下移」调整顺序。「替换」为默认选项，整批文件一起替换当前规则。「合并」保留当前规则，按顺序追加选中的文件。相同文件只加载一次。整批读取成功才会切换。
- 第一份文件决定初始「只看命中」状态。追加到已有规则时保留当前视图。规则按文件顺序生效，同名分组在树中合并展示。跨文件引用捕获变量时，把定义变量的文件放在前面。
- 合并后可在标题栏查看文件名，悬停在日志标题上可查看完整路径。按 Ctrl+S 会提示另存为，源文件保持原样。

### 按文件名自动载入

在 **规则 → 按文件名自动载入** 中点击「新增」，选择通配符或正则表达式，添加一份或多份 `.tat`，选择替换或合并。可勾选启停、调整先后顺序，在「试配文件名」里预览结果。初始列表为空，配置保存在本机当前用户下。

匹配只看文件名，忽略大小写。通配符匹配完整文件名，例如 `service*.log*` 同时匹配 `service.log` 和 `service.log.1`。正则表达式可用 `^` 和 `$` 限定首尾。多条命中时自上而下执行，后面的「替换」会清掉此前匹配的文件。

自动载入随新日志切换，未匹配时恢复之前手动选择的规则。指定规则文件与日志一起打开时优先使用指定文件。当前规则有未保存的编辑时跳过自动切换。F5 重读、切换编码和 ANSI 保留当前规则。

## 常用操作

右键日志正文或行号，可以复制原行号、按这一行的内容查找，或新建包含和排除规则。多选时，复制选中行和标记会作用于全部选中行，查找和建规则使用右键点击的那一行。右侧原文对照也支持这些操作。

macOS 将下表的 Ctrl 换成 Command。「只看命中」单独使用 ⌘⌥F，⌘H 保留给系统隐藏窗口。

| 快捷键 | 操作 |
| --- | --- |
| Ctrl+F，Enter / Shift+Enter，F3 / Shift+F3 | 全文查找与前后跳转。手动跳转到过滤范围外时显示原文 |
| Ctrl+H，F6 | 只看命中，打开或关闭右侧原文对照 |
| Space / Shift+Space | 前后切换过滤命中 |
| A–Z，Shift+字母，Ctrl+Shift+字母 | 前后定位对应规则，切换前 26 条规则 |
| Ctrl+1–8，1–8，Shift+1–8 | 标记选中行，在同类标记间跳转 |
| Ctrl+G，F5 | 跳到原行号，重读当前文件 |
| Ctrl+N，Ctrl+S，F12 | 新增、保存、另存规则 |
| Ctrl+L，Ctrl+0 | 载入一份或多份规则，恢复默认缩放 |
| Ctrl+C，Ctrl+E | 复制选中行，导出当前视图为 UTF-8 文本 |
| Ctrl+滚轮 | 同时缩放行号、命中行和原文对照，包括绝对字号的规则。临时缩放不改变保存的字号 |

## 构建与验证

需要 64 位编译器、CMake 3.21+、Qt 6.4+、PCRE2-8、Boost.Regex、ICU、iconv、libzip、libarchive 3.5+（内置 gzip、bzip2、xz、zstd 和 LZ4 解压支持）。Ubuntu 24.04 可安装 `build-essential cmake ninja-build qt6-base-dev libpcre2-dev libboost-regex-dev libicu-dev libzip-dev libarchive-dev`。MSYS2 UCRT64 对应包为 `mingw-w64-ucrt-x86_64-` 前缀的 gcc、cmake、ninja、qt6-base、qt6-translations、pcre2、boost、icu、libiconv、libzip、libarchive。

```sh
cmake -S . -B build -GNinja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
build/tat-bench examples/thread.txt examples/thread.tat ERROR Auto --ansi
# Windows UCRT64，可选生成便携目录
bash package-windows.sh build dist/TatNative
```

Apple 芯片 Mac 构建使用 Homebrew 的 Qt 及依赖。部署目标需兼容实际安装的所有动态库。以下命令适用于 macOS 26 版的依赖。

```sh
brew install cmake ninja qtbase boost pcre2 icu4c libzip libarchive
cmake -S . -B build -GNinja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 -DICU_ROOT="$(brew --prefix icu4c)" \
  -DCMAKE_PREFIX_PATH="$(brew --prefix libarchive);$(brew --prefix qtbase);$(brew --prefix icu4c);$(brew --prefix pcre2);$(brew --prefix boost);$(brew --prefix libzip)"
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
bash package-macos.sh build mac-dist
```

打包脚本使用本机架构，生成可独立运行的应用和 ZIP。可通过 `TAT_SUPPORT_DIR` 指定带有 `licenses/` 及匹配 Qt 版本的 `qt6/translations/qtbase_zh_CN.qm` 的绝对路径，补充分发说明和中文对话框资源。

可设置 `TAT_TEST_FILTER_DIR` 指向现有规则目录，在临时目录验证另存和重读。运行 `test_search --benchmark` 比较合成数据。运行 `tat-bench 日志文件 规则文件或- 字面词 Auto --ansi` 单独计时读取建索引、过滤、查找，普通查找与等价 PCRE2 交替运行，去掉预热后取五次中位数，逐次对比行号集合。

日志以只读内存快照和 64 位行偏移表保存，原文件轮转不影响已打开的内容。需要足够内存容纳 UTF-8 正文、每行 8 字节的索引和匹配结果。切换文件或编码期间新旧快照可能同时占用内存。独立规则并行扫描，带变量的规则按顺序计算。视图只创建可见行控件，单行预览上限为 128 KiB，全文检索、复制、导出使用完整行。
