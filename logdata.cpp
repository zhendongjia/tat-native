#include "logdata.h"

#include <QFile>
#include <iconv.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <climits>
#include <cstring>
#include <limits>
#include <type_traits>

namespace {
constexpr qsizetype blockSize = 4 * 1024 * 1024;

bool validUtf8(QByteArrayView data, const std::atomic_bool &stop)
{
    while (!data.empty()) {
        if (stop.load(std::memory_order_relaxed)) return false;
        auto n = std::min(data.size(), blockSize);
        // Keep an entire multi-byte code point on one side of the boundary.
        if (n < data.size())
            while (n && (data[n] & 0xc0) == 0x80) --n;
        if (!n || !data.first(n).isValidUtf8()) return false;
        data = data.sliced(n);
    }
    return true;
}

// Some versions of libiconv take const char **, POSIX uses char **.
size_t convert(auto fn, iconv_t cd, const char *&src, size_t &left, char *&dst, size_t &room)
{
    if constexpr (std::is_invocable_v<decltype(fn), iconv_t, const char **, size_t *, char **, size_t *>) {
        return fn(cd, &src, &left, &dst, &room);
    } else {
        auto *p = const_cast<char *>(src);
        const auto result = fn(cd, &p, &left, &dst, &room);
        src = p;
        return result;
    }
}

bool toUtf8(QByteArrayView data, const QString &encoding, QByteArray &out, qint64 &replacements,
            const std::atomic_bool &stop, QString &error)
{
    struct Converter {
        iconv_t cd;
        ~Converter() { if (cd != (iconv_t)-1) iconv_close(cd); }
    } converter{iconv_open("UTF-8", encoding.toLatin1().constData())};
    if (converter.cd == (iconv_t)-1) {
        error = QStringLiteral("此系统不支持编码 %1").arg(encoding);
        return false;
    }
    const char *src = data.data();
    size_t left = size_t(data.size());
    const size_t unit = encoding.startsWith("UTF-16") ? 2 : encoding.startsWith("UTF-32") ? 4 : 1;
    out.reserve(data.size());
    std::array<char, 64 * 1024> buffer;
    while (left) {
        if (stop.load(std::memory_order_relaxed)) return false;
        char *dst = buffer.data();
        size_t room = buffer.size();
        auto rc = convert(iconv, converter.cd, src, left, dst, room);
        int reason = errno;
        out.append(buffer.data(), dst - buffer.data());
        if (rc != size_t(-1) || reason == E2BIG) continue;
        if (reason != EILSEQ && reason != EINVAL) {
            error = QStringLiteral("转换 %1 失败，字节位置 %2").arg(encoding).arg(data.size() - left);
            return false;
        }
        // All supported encodings are stateless. Resume on the next code
        // unit, keeping the remainder of a damaged log navigable.
        out.append("\xef\xbf\xbd", 3);
        ++replacements;
        const auto skip = std::min(left, unit);
        src += skip;
        left -= skip;
    }
    // Search engines may use a no-UTF-check fast path on the snapshot.
    if (!validUtf8(out, stop)) {
        if (!stop) error = QStringLiteral("%1 转换后仍含无效 UTF-8 字节").arg(encoding);
        return false;
    }
    return true;
}

const char *findByte(const char *p, const char *end, char byte)
{
    auto *pos = static_cast<const char *>(std::memchr(p, byte, size_t(end - p)));
    return pos ? pos : end;
}

QRgb ansiColor(int value)
{
    // xterm indexed colours: base and bright, 6x6x6 RGB cube, grey ramp.
    constexpr int base[] = {
        0x000000, 0xcd0000, 0x00cd00, 0xcdcd00, 0x0000ee, 0xcd00cd, 0x00cdcd, 0xe5e5e5,
        0x7f7f7f, 0xff0000, 0x00ff00, 0xffff00, 0x5c5cff, 0xff00ff, 0x00ffff, 0xffffff
    };
    if (value < 16) return 0xff000000u | base[value];
    if (value < 232) {
        auto level = [](int v) { return v ? 55 + 40 * v : 0; };
        value -= 16;
        return qRgb(level(value / 36), level(value / 6 % 6), level(value % 6));
    }
    int v = 8 + 10 * (value - 232);
    return qRgb(v, v, v);
}
} // namespace

QStringList LogData::encodings()
{
    return {"Auto", "UTF-8", "GB18030", "GBK", "BIG5", "UTF-16LE", "UTF-16BE",
            "UTF-32LE", "UTF-32BE", "WINDOWS-1252", "ISO-8859-1", "SHIFT_JIS", "EUC-KR"};
}

std::shared_ptr<LogData> LogData::open(const QString &path, const QString &encoding,
                                       bool ansi, const std::atomic_bool &stop, QString &error)
try {
    error.clear();
    if (stop) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        error = file.errorString();
        return {};
    }
    const auto n = file.size();
    if (n < 0 || n >= std::numeric_limits<qsizetype>::max() || file.isSequential()) {
        error = QStringLiteral("需要可读取且长度已知的普通文件");
        return {};
    }
    // A private snapshot avoids faults on concurrent truncation or log
    // rotation. Read straight into its final allocation, with no QFile cache.
    QByteArray buffer(qsizetype(n), Qt::Uninitialized);
    for (qint64 pos = 0; pos < n;) {
        if (stop) return {};
        qint64 got = file.read(buffer.data() + pos, std::min<qint64>(n - pos, blockSize));
        if (got <= 0) {
            error = got < 0 ? file.errorString() : QStringLiteral("文件在读取期间被截短，请重新加载");
            return {};
        }
        pos += got;
    }
    file.close();
    return fromBytes(std::move(buffer), encoding, ansi, stop, error);
} catch (const std::bad_alloc &) {
    error = QStringLiteral("内存不足，无法读取日志快照");
    return {};
}

std::shared_ptr<LogData> LogData::fromBytes(QByteArray bytes, const QString &encoding,
                                            bool ansi, const std::atomic_bool &stop, QString &error)
try {
    error.clear();
    if (stop) return {};
    auto log = std::shared_ptr<LogData>(new LogData);
    log->bytes_ = bytes.size();
    auto &codec = log->encoding_;
    codec = encoding.trimmed().toUpper();
    const bool automatic = codec.isEmpty() || codec == "AUTO";
    if (automatic) codec = "UTF-8";
    if (!encodings().contains(codec)) {
        error = QStringLiteral("未知编码 %1").arg(encoding);
        return {};
    }

    // UTF-32LE has the same first two bytes as UTF-16LE.
    static const struct { QByteArrayView prefix; const char *name; } boms[] = {
        {{"\xff\xfe\0\0", 4}, "UTF-32LE"}, {{"\0\0\xfe\xff", 4}, "UTF-32BE"},
        {{"\xef\xbb\xbf", 3}, "UTF-8"}, {{"\xff\xfe", 2}, "UTF-16LE"}, {{"\xfe\xff", 2}, "UTF-16BE"}
    };
    qsizetype start = 0;
    for (auto &bom : boms) {
        if ((automatic || codec == bom.name) && QByteArrayView(bytes).startsWith(bom.prefix)) {
            start = bom.prefix.size();
            codec = QString::fromLatin1(bom.name);
            break;
        }
    }
    auto body = QByteArrayView(bytes).sliced(start);
    if (codec == "UTF-8" && validUtf8(body, stop)) {
        log->text_ = std::move(bytes);
        log->text_.detach(); // A caller may have supplied a non-owning fromRawData() buffer.
    } else {
        if (stop) return {};
        if (automatic && !start) codec = "GB18030";
        if (!toUtf8(body, codec, log->text_, log->replacements_, stop, error)) return {};
        bytes.clear();
        start = 0;
    }
    if (ansi && !log->stripAnsi(start, stop)) return {};
    if (!log->indexLines(start, stop, error) || stop) return {};
    return log;
} catch (const std::bad_alloc &) {
    error = QStringLiteral("内存不足，无法建立日志索引");
    return {};
}

bool LogData::indexLines(qsizetype start, const std::atomic_bool &stop, QString &error)
{
    offsets_.reserve(std::min<qsizetype>(text_.size() / 128, 32 * 1024 * 1024) + 1);
    offsets_.push_back(start);
    auto append = [&](qint64 end, int separator) {
        const auto length = end - separator - offsets_.back();
        if (length > INT_MAX || offsets_.size() > size_t(INT_MAX)) {
            error = QStringLiteral("单行字节数或行数超过 2,147,483,647");
            return false;
        }
        maxLine_ = std::max(maxLine_, int(length));
        offsets_.push_back(end);
        return true;
    };

    // Advance two memchr cursors independently, so even mixed or CR-only
    // logs take linear time. Never split a CRLF pair across scan blocks.
    const char *base = text_.constData();
    const char *last = base + text_.size();
    for (auto *begin = base + start; begin < last;) {
        if (stop) return false;
        auto *end = begin + std::min<qsizetype>(last - begin, blockSize);
        if (end < last && end[-1] == '\r' && *end == '\n') ++end;
        auto *cr = findByte(begin, end, '\r');
        auto *lf = findByte(begin, end, '\n');
        while (lf < end || cr < end) {
            auto *pos = std::min(lf, cr);
            const int width = (pos == cr && lf < end && lf == cr + 1) ? 2 : 1;
            const auto *next = pos + width;
            if (!append(next - base, width)) return false;
            if (cr < next) cr = findByte(next, end, '\r');
            if (lf < next) lf = findByte(next, end, '\n');
        }
        begin = end;
    }
    return offsets_.back() == text_.size() || append(text_.size(), 0);
}

void LogData::Style::apply(QByteArrayView params)
{
    std::array<int, 64> args{};
    int n = 1;
    char previous = 0;
    for (char c : params) {
        if (c == ';' || c == ':') {
            if (previous == ':' && c == ':') continue; // omitted colour space in 38:2::R:G:B
            if (n == int(args.size())) return;
            ++n;
        } else {
            args[n - 1] = std::min(1000, args[n - 1] * 10 + c - '0');
        }
        previous = c;
    }
    for (int i = 0; i < n; ++i) {
        const int code = args[i];
        switch (code) {
        case 0: *this = {}; break;
        case 1: case 22: bold = code == 1; break;
        case 3: case 23: italic = code == 3; break;
        case 4: case 24: underline = code == 4; break;
        case 7: case 27: inverse = code == 7; break;
        case 9: case 29: strike = code == 9; break;
        case 39: fg = 0; break;
        case 49: bg = 0; break;
        case 38: case 48: {
            auto &color = code == 38 ? fg : bg;
            if (++i >= n) return;
            if (args[i] == 5 && i + 1 < n) {
                if (args[++i] <= 255) color = ansiColor(args[i]);
            } else if (args[i] == 2 && i + 3 < n) {
                int r = args[i + 1], g = args[i + 2], b = args[i + 3];
                if (r <= 255 && g <= 255 && b <= 255) color = qRgb(r, g, b);
                i += 3;
            } else return;
            break;
        }
        default:
            if (code >= 30 && code <= 37) fg = ansiColor(code - 30);
            if (code >= 40 && code <= 47) bg = ansiColor(code - 40);
            if (code >= 90 && code <= 97) fg = ansiColor(code - 90 + 8);
            if (code >= 100 && code <= 107) bg = ansiColor(code - 100 + 8);
        }
    }
}

QTextCharFormat LogData::Style::format() const
{
    QTextCharFormat f;
    if (inverse) {
        f.setForeground(bg ? QColor::fromRgba(bg) : QColor(Qt::white));
        f.setBackground(fg ? QColor::fromRgba(fg) : QColor(Qt::black));
    } else {
        if (fg) f.setForeground(QColor::fromRgba(fg));
        if (bg) f.setBackground(QColor::fromRgba(bg));
    }
    if (bold) f.setFontWeight(QFont::Bold);
    if (italic) f.setFontItalic(true);
    if (underline) f.setFontUnderline(true);
    if (strike) f.setFontStrikeOut(true);
    return f;
}

bool LogData::stripAnsi(qsizetype start, const std::atomic_bool &stop)
{
    // Compact in place. Keep style changes at their new absolute UTF-8
    // offsets, so a style can span lines without allocating per-row objects.
    char *base = text_.data();
    const char *end = base + text_.size();
    const char *src = base + start;
    char *dst = base + start;
    Style style;
    auto copyUntil = [&](const char *p) {
        if (dst != src) std::memmove(dst, src, size_t(p - src));
        dst += p - src;
    };
    for (auto *p = src; p < end;) {
        if (stop) return false;
        p = findByte(p, end, '\x1b');
        if (end - p < 3) break;
        if (*++p != '[') continue;
        const char *params = ++p;
        while (p < end && ((*p >= '0' && *p <= '9') || *p == ';' || *p == ':')) ++p;
        if (p == end || *p != 'm') continue; // Preserve non-SGR and incomplete escape sequences.
        copyUntil(params - 2);
        style.apply({params, p - params});
        src = ++p;
        const auto offset = dst - base;
        if (!changes_.empty() && changes_.back().offset == offset) changes_.pop_back();
        if (style != (changes_.empty() ? Style{} : changes_.back().style))
            changes_.push_back({offset, style});
    }
    copyUntil(end);
    text_.resize(dst - base);
    return true;
}

QList<QTextLayout::FormatRange> LogData::formats(int row) const
{
    QList<QTextLayout::FormatRange> result;
    if (changes_.empty()) return result;
    auto view = line(row);
    if (view.empty()) return result;
    auto pos = offsets_[row];
    const auto end = pos + view.size();
    auto it = std::upper_bound(changes_.begin(), changes_.end(), pos,
                               [](qint64 offset, const Change &c) { return offset < c.offset; });
    Style style = it == changes_.begin() ? Style{} : std::prev(it)->style;
    int start = 0;
    while (pos < end) {
        const auto next = it == changes_.end() ? end : std::min(end, it->offset);
        if (style == Style{} && next == end) break;
        int length = 0;
        for (auto i = pos; i < next; ++i) {
            // Valid UTF-8. Each leading byte represents one UTF-16 unit,
            // or a surrogate pair for code points above U+FFFF.
            const auto c = static_cast<unsigned char>(text_[i]);
            length += ((c & 0xc0) != 0x80) + (c >= 0xf0);
        }
        if (style != Style{}) result.append({start, length, style.format()});
        start += length;
        pos = next;
        if (it != changes_.end()) style = (it++)->style;
    }
    return result;
}
