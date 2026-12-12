#pragma once

#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QByteArrayView>
#include <atomic>
#include <memory>
#include <vector>

class LogData;
struct Rule;

struct SearchResult {
    std::vector<int> rows;   // Original zero-based rows, in file order.
    std::vector<int> colors; // Corresponding index of first colored inclusion, or -1.
    QList<int> counts;       // Hits per rule, before exclusions. Disabled rules count as zero.
    QString error;
    qint64 elapsedMs = 0;
};

// All input is read-only. Call on a background thread and discard cancelled results.
SearchResult scan(const LogData &data, const QList<Rule> &rules,
                  const QHash<int, quint8> &markers, const std::atomic_bool &stop);

// Non-empty match ranges for painting one visible line, in UTF-16 code units.
QList<QPair<int, int>> matchRanges(const QString &line, const Rule &rule);

// Compiled matcher for a sequential pass with capture-dependent rules.
// One instance per worker. Input must be valid UTF-8 from LogData.
class LineMatcher {
public:
    explicit LineMatcher(const Rule &rule);
    ~LineMatcher();
    QString error() const;
    bool match(QByteArrayView line, QStringList *captures = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
