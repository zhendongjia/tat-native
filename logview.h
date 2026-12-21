#pragma once

#include "filters.h"
#include "logdata.h"
#include "search.h"

#include <QAbstractScrollArea>
#include <QCache>
#include <functional>

class QLabel;
class LogRow;
class LogView final : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit LogView(QWidget *parent = nullptr);
    void setData(std::shared_ptr<const LogData> data, int anchor = 0);
    void setFilter(std::shared_ptr<const SearchResult> result, const QList<Rule> &rules, bool only);
    void setFind(std::shared_ptr<const SearchResult> result, const Rule &rule);
    void setMarks(const QHash<int, quint8> &marks);
    void setTextFont(const QFont &font, qreal zoom = 0);
    void setWrap(bool on);
    int rowCount() const;
    int current() const;
    int source(int index) const;
    int indexOf(int original) const;
    int pageSize() const;
    bool filtered() const { return only_; }
    void go(int original, bool center = true);
    void cycle(const std::vector<int> &rows, bool backwards, bool inclusive = false);
    void selectAll();
    void copy(bool withNumbers = false) const;
    void forSelection(const std::function<void(int)> &fn) const;
    int selectionSize() const;
    QFont textFont() const { return base_; }
    QFont fontFor(int row) const;

signals:
    void cursorMoved(int original);
    void activated();
    void menuRequested(QPoint globalPos, int original);
    void toggleMark(int number);
    void cycleMark(int number, bool backwards);
    void cycleRule(int index, bool backwards);
    void toggleRule(int index);
    void zoom(int delta);

protected:
    void showEvent(QShowEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void scrollContentsBy(int, int) override;
    void focusInEvent(QFocusEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

private:
    friend class LogRow;
    void refresh();
    void geometryChanged();
    QString previewText(int index) const;
    QList<QTextLayout::FormatRange> formats(int row, const QString &text) const;
    QTextLayout *wrapped(int index);
    qint64 visualStart(int index) const;
    int rowAt(qint64 visual) const;
    int indexAt(int y) const;
    void scrollToVisual(qint64 visual);
    void select(int index, Qt::KeyboardModifiers mods = {}, bool center = false);
    int styleIndex(int row) const;
    const QFont &styleFont(int id) const { return id < 0 ? base_ : ruleFonts_.at(id); }
    bool selected(int index) const;
    std::shared_ptr<const LogData> data_;
    std::shared_ptr<const SearchResult> filter_, find_;
    QList<Rule> rules_;
    Rule query_;
    QFont base_;
    qreal zoom_ = 0;
    QList<QFont> ruleFonts_;
    QHash<int, quint8> marks_;
    QList<LogRow *> pool_;
    QLabel *empty_;
    // Disjoint inclusive ranges in visible-index space. Ctrl+A is constant time.
    QMap<int, int> ranges_;
    int cursor_ = -1, anchor_ = -1;
    int lineHeight_ = 24, gutter_ = 82;
    // Only rows visited at the current width contribute extra visual lines.
    QHash<int,qint64> extra_;
    QCache<int,QTextLayout> layouts_{512};
    bool wrap_ = false, refreshing_ = false;
    bool only_ = false;
};
