#pragma once

#include <QByteArray>
#include <QStringList>
#include <QTextLayout>

#include <atomic>
#include <memory>
#include <vector>

// Immutable UTF-8 snapshot. Views returned by line() stay valid until the
// snapshot is destroyed, even when the source is overwritten or truncated.
class LogData final {
public:
    static std::shared_ptr<LogData> open(const QString &path, const QString &encoding,
                                         bool ansi, const std::atomic_bool &stop, QString &error);
    static std::shared_ptr<LogData> fromBytes(QByteArray bytes, const QString &encoding,
                                              bool ansi, const std::atomic_bool &stop, QString &error);
    static QStringList encodings();

    int size() const { return int(offsets_.size() - 1); }
    int maxLineBytes() const { return maxLine_; }
    qint64 bytes() const { return bytes_; }
    QString encoding() const { return encoding_; }
    qint64 replacements() const { return replacements_; }

    // Lines are zero-based, without CR/LF. A present but empty line has a
    // non-null address, and an out-of-range row returns a null view.
    QByteArrayView line(int row) const {
        if (row < 0 || row >= size())
            return {};
        const char *p = text_.constData();
        auto start = offsets_[row];
        auto end = offsets_[row + 1];
        if (end > start && p[end - 1] == '\n') --end;
        if (end > start && p[end - 1] == '\r') --end;
        return {p + start, end - start};
    }

    // Start and length use UTF-16 positions in QString::fromUtf8(line(row)).
    QList<QTextLayout::FormatRange> formats(int row) const;

private:
    LogData() = default;
    bool indexLines(qsizetype start, const std::atomic_bool &stop, QString &error);
    bool stripAnsi(qsizetype start, const std::atomic_bool &stop);

    struct Style {
        quint32 fg = 0, bg = 0; // opaque ARGB or 0 for the default
        bool bold = false, italic = false, underline = false, inverse = false, strike = false;
        bool operator==(const Style &) const = default;
        void apply(QByteArrayView params);
        QTextCharFormat format() const;
    };
    struct Change {
        qint64 offset;
        Style style;
    };

    QByteArray text_;
    QString encoding_;
    qint64 bytes_ = 0, replacements_ = 0;
    int maxLine_ = 0;
    std::vector<qint64> offsets_;
    std::vector<Change> changes_;
};
