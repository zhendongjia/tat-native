# 宣传站和演示视频

演示使用 [9 行合成日志](../examples/thread.txt) 和桌面应用的实际控件。网页直接读取构建时嵌入的样例，不上传访客数据。预览图来自「原文对照」，配乐由 `film/score.py` 合成。

## 生成素材

在 Windows MSYS2 UCRT64 中准备[应用的构建依赖](../README.md#构建与验证)、FFmpeg（含 libx264 和 libwebp）、Python、NumPy 和 SciPy。画面排版使用 Windows 的中文、拉丁和等宽字体。请用单独的工作目录，脚本会更新里面的产物。

从项目根目录运行以下命令。

```bash
export PYTHONUTF8=1
bash promo/render.sh D:/TATNative/promo-work
```

`capture/` 从桌面程序的控件树渲染四个状态，配置使用临时目录。脚本随后生成示例包、海报、图标、检查帧和 40 秒的 1080p30 视频。FFprobe 核对画面与音轨长度、帧数、色彩和编码。

## 打包静态网站

将三个已验证的桌面包放到工作目录的上一级。下方示例使用 `D:/TATNative`。若已有发布校验清单，先用 `sha256sum -c SHA256SUMS.txt` 验证，保留原清单。只在准备新版本时重新生成清单。

```bash
(
    cd /d/TATNative
    sha256sum TatNative-Windows-x64.zip TatNative-macOS-arm64.zip \
      TatNative-Ubuntu24.04-x64.tar.gz > SHA256SUMS.txt
)
python promo/assemble.py D:/TATNative
```

打包程序校验三个安装包，并将日志数组写入生成版的 JavaScript。需要同时更新首页的版本、包大小、最低系统和性能说明。输出包含以下内容。

- `site/index.html` 可离线打开，也可连同其余 15 个文件放在静态服务器上。视频需要正确的 MP4 类型和字节范围支持。
- `TAT-Native-site.zip` 只包含清单列出的成品，解压后可直接访问。
- `TAT-Native.mp4` 是独立成片。

## 发布前核对

1. 在浏览器中切换筛选，原文 9 行、搜索 5 行、跟踪 2 行。检查默认第 5、8 行和锁定后的第 5、7 行。
2. 打开并关闭视频、放大四个界面、切换性能图，核对手机宽度下操作入口。
3. 校验线上每个文件的 SHA-256 与离线包一致。用视频中段的 Range 请求核实返回 206。
4. 基准数据反映单次测试环境。读取、建立索引、过滤与内存搜索应分开统计，替换数字时同步更新视频画面和网页。
