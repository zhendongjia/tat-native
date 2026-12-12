#include "logdata.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QTemporaryFile>

#include <cstring>

#define CHECK(condition) do { if (!(condition)) { qCritical() << __LINE__ << #condition; return 1; } } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    std::atomic_bool stop = false;
    QString error;
    auto load = [&](QByteArray data, const QString &codec = "Auto", bool sgr = false) {
        auto log = LogData::fromBytes(std::move(data), codec, sgr, stop, error);
        if (!log && !error.isEmpty()) qWarning() << error;
        return log;
    };

    // Optional high-memory test. Put a known line beyond the 32-bit boundary.
    if (app.arguments().contains("--large")) {
        constexpr qint64 length = (qint64(1) << 32) + 256;
        QByteArray source(length, 'A');
        for (qint64 i = 255; i < length; i += 256) source[i] = '\n';
        source[length - 256] = 'Z';
        QElapsedTimer t;
        t.start();
        auto log = load(std::move(source));
        CHECK(log && log->bytes() == length && log->size() == length / 256);
        CHECK(log->maxLineBytes() == 255);
        CHECK(log->line(log->size() - 1).startsWith('Z'));
        qInfo() << length << "bytes, validate + index in" << t.elapsed() << "ms,"
                << length * 1e3 / t.nsecsElapsed() << "MB/s";
        return 0;
    }

    auto empty = load({});
    CHECK(empty && empty->size() == 0 && empty->bytes() == 0 && empty->maxLineBytes() == 0);
    CHECK(empty->line(0).isNull() && empty->formats(0).isEmpty());
    char borrowed[] = "abc";
    auto owned = load(QByteArray::fromRawData(borrowed, 3));
    borrowed[1] = 'x';
    CHECK(owned && owned->line(0) == "abc");
    auto mixed = load("\nA\r\nb\rcd\n\nZ");
    CHECK(mixed && mixed->size() == 6 && mixed->maxLineBytes() == 2);
    CHECK(mixed->line(-1).isNull() && mixed->line(6).isNull());
    CHECK(mixed->line(0).empty() && !mixed->line(0).isNull());
    CHECK(mixed->line(1) == "A" && mixed->line(2) == "b" && mixed->line(3) == "cd");
    CHECK(mixed->line(4).empty() && mixed->line(5) == "Z");
    auto bin = load(QByteArray("x\0y\r\r", 5));
    CHECK(bin && bin->size() == 2 && bin->line(0).size() == 3 && bin->line(1).empty());
    auto boundary = load(QByteArray(4 * 1024 * 1024 - 1, 'a') + "\r\n中\n");
    CHECK(boundary && boundary->size() == 2 && boundary->line(1) == "中");
    auto utfBoundary = load(QByteArray(4 * 1024 * 1024 - 1, 'a') + "🌏\n");
    CHECK(utfBoundary && utfBoundary->encoding() == "UTF-8" && utfBoundary->line(0).endsWith("🌏"));

    CHECK(LogData::encodings().first() == "Auto");
    for (const auto &name : LogData::encodings()) CHECK(load({}, name));
    auto bom = load(QByteArray::fromHex("efbbbf"));
    CHECK(bom && bom->size() == 0 && bom->bytes() == 3);
    for (const auto &hex : {"efbbbfe4b8ad0a", "fffe2d4e0a00", "feff4e2d000a",
                            "fffe00002d4e00000a000000", "0000feff00004e2d0000000a"}) {
        auto u = load(QByteArray::fromHex(hex));
        CHECK(u && u->size() == 1 && u->line(0) == "中" && !u->replacements());
    }
    auto gb = load(QByteArray::fromHex("d6d0cec40d0a"));
    CHECK(gb && gb->encoding() == "GB18030" && gb->line(0) == "中文" && gb->bytes() == 6);
    CHECK(load(QByteArray::fromHex("a4a4a4e5"), "Big5")->line(0) == "中文");
    CHECK(load(QByteArray::fromHex("80"), "windows-1252")->line(0) == "€");
    CHECK(load(QByteArray::fromHex("e9"), "ISO-8859-1")->line(0) == "é");
    auto damaged = load(QByteArray::fromHex("ff610af09f"), "UTF-8");
    CHECK(damaged && damaged->replacements() > 0 && damaged->line(0) == "�a");
    CHECK(damaged->line(1).isValidUtf8());
    CHECK(!LogData::fromBytes("text", "unknown", false, stop, error) && !error.isEmpty());

    const QByteArray text("中🌏\x1b[1;31;48;5;21m红\nred\x1b[0m plain\r\n\x1b[38;2;2;33;255mX\x1b[m!");
    auto raw = load(text);
    CHECK(raw && raw->formats(0).empty() && raw->line(0).contains("\x1b[1;31"));
    auto ansi = load(text, "Auto", true);
    CHECK(ansi && ansi->bytes() == text.size() && ansi->size() == 3);
    CHECK(ansi->line(0) == "中🌏红" && ansi->line(1) == "red plain" && ansi->line(2) == "X!");
    auto formats = ansi->formats(0);
    CHECK(formats.size() == 1 && formats[0].start == 3 && formats[0].length == 1);
    CHECK(formats[0].format.fontWeight() == QFont::Bold);
    CHECK(formats[0].format.foreground().color() == QColor(205, 0, 0));
    CHECK(formats[0].format.background().color() == QColor(0, 0, 255));
    auto carried = ansi->formats(1);
    CHECK(carried.size() == 1 && carried[0].start == 0 && carried[0].length == 3);
    CHECK(ansi->formats(2)[0].format.foreground().color() == QColor(2, 33, 255));
    auto badEsc = load("ok\x1b[K\x1b[31", "Auto", true);
    CHECK(badEsc && badEsc->line(0) == "ok\x1b[K\x1b[31");
    auto multi = load("\x1b[92m\x1b[4mA\x1b[24;39m☃\x1b[38:2::1:2:3mB\x1b[m", "Auto", true);
    CHECK(multi && multi->line(0) == "A☃B");
    auto colors = multi->formats(0);
    CHECK(colors.size() == 2 && colors[0].format.fontUnderline() && colors[1].start == 2);
    CHECK(colors[1].format.foreground().color() == QColor(1, 2, 3));
    auto both = load("\x1b[38;2;0;4;5;48:2::1:2:3mXY\x1b[m", "Auto", true)->formats(0);
    CHECK(both.size() == 1 && both[0].format.foreground().color() == QColor(0, 4, 5));
    CHECK(both[0].format.background().color() == QColor(1, 2, 3));

    QTemporaryFile file;
    CHECK(file.open() && file.write("original") == 8 && file.flush());
    auto snapshot = LogData::open(file.fileName(), "Auto", false, stop, error);
    CHECK(snapshot && error.isEmpty() && file.resize(0));
    CHECK(snapshot->line(0) == "original");
    CHECK(LogData::open(file.fileName(), "Auto", false, stop, error)->size() == 0);
    auto missing = file.fileName();
    CHECK(file.remove());
    CHECK(!LogData::open(missing, "Auto", false, stop, error) && !error.isEmpty());
    stop = true;
    CHECK(!load("cancel") && error.isEmpty());
    return 0;
}
