#include "logview.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <algorithm>
#include <climits>

namespace {
int positionOf(const std::vector<int> &rows, int line) {
    return int(std::lower_bound(rows.begin(), rows.end(), line) - rows.begin());
}
}

// Only the visible rows exist as widgets. A screen reader sees their current
// text via QLabel's native accessible interface, never millions of model rows.
class LogRow final : public QLabel {
public:
    explicit LogRow(LogView *view) : QLabel(view->viewport()), view_(view) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setObjectName("logRow");
        setTextFormat(Qt::PlainText);
    }
    void display(int index) {
        index_ = index;
        int row = view_->source(index);
        auto bytes = view_->data_->line(row);
        // Keep pathological binary/no-newline input out of the font shaper.
        constexpr int preview = 128 * 1024;
        auto text = QString::fromUtf8(bytes.first(std::min<qsizetype>(bytes.size(), preview)));
        if (bytes.size() > preview) text += tr("  … [超长行，复制或导出可获取全文]");
        if (text_ != text || row != row_) {
            text_ = std::move(text);
            row_ = row;
            setAccessibleName(QString::number(row + 1) + "  " + text_.left(4096));
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        auto &v = *view_;
        const int style = v.styleIndex(row_);
        const Rule *rule = style < 0 ? nullptr : &v.rules_.at(style);
        bool selected = v.selected(index_);
        bool dim = !v.only_ && v.filter_ && !std::binary_search(
            v.filter_->rows.begin(), v.filter_->rows.end(), row_);
        QColor fg = rule && rule->fg.isValid() ? rule->fg : QColor(dim ? "#8491a1" : "#203246");
        QColor bg = rule && rule->bg.isValid() ? rule->bg : QColor("#ffffff");
        p.fillRect(rect(), bg);
        p.fillRect(0, 0, v.gutter_, height(), selected ? QColor("#d6e8fc") : QColor("#f4f7fa"));
        if (selected) {
            p.fillRect(v.gutter_, 0, width() - v.gutter_, height(), QColor(49,130,220,36));
            p.fillRect(0, 0, 3, height(), QColor("#1769bd"));
        }
        p.setPen(selected ? QColor("#185ba6") : QColor("#6f8195"));
        p.setFont(v.base_);
        p.drawText(QRect(0,0,v.gutter_-10,height()), Qt::AlignVCenter | Qt::AlignRight,
                   QString::number(row_ + 1));
        p.setPen(QColor("#d9e3ed"));
        p.drawLine(v.gutter_-1, 0, v.gutter_-1, height());

        auto marks = v.marks_.value(row_);
        if (marks) {
            QString flags;
            for (int i = 0; i < 8; ++i) if (marks & (1<<i)) flags += QString::number(i+1);
            p.setPen(QColor("#a45105"));
            QFont tag = font();
            tag.setBold(true);
            tag.setPixelSize(11);
            p.setFont(tag);
            p.drawText(QRect(5,0,62,height()), Qt::AlignLeft|Qt::AlignVCenter, flags);
        }
        p.setClipRect(v.gutter_, 0, width() - v.gutter_, height());
        p.setPen(fg);
        const auto &font = v.styleFont(style);
        int x = v.gutter_ + 10 - v.horizontalScrollBar()->value();
        auto formats = v.data_->formats(row_);
        if (v.find_ && std::binary_search(v.find_->rows.begin(), v.find_->rows.end(), row_)) {
            QTextCharFormat highlight;
            highlight.setBackground(QColor("#ffe28a"));
            highlight.setForeground(QColor("#34270a"));
            for (auto [start, size] : matchRanges(text_, v.query_))
                formats.append({start, size, highlight});
        }
        if (formats.isEmpty() && !text_.contains('\t')) {
            p.setFont(font);
            QFontMetrics fm(font);
            p.drawText(x, (height()-fm.height())/2 + fm.ascent(), text_);
            return;
        }
        QTextLayout layout(text_, font);
        QTextOption options;
        options.setTabStopDistance(4 * QFontMetricsF(font).horizontalAdvance(' '));
        options.setWrapMode(QTextOption::NoWrap);
        layout.setTextOption(options);
        layout.setFormats(formats);
        layout.beginLayout();
        auto line = layout.createLine();
        layout.endLayout();
        if (line.isValid()) layout.draw(&p, QPointF(x, (height() - line.height())/2));
    }
private:
    LogView *view_;
    QString text_;
    int index_ = -1, row_ = -1;
};

LogView::LogView(QWidget *parent) : QAbstractScrollArea(parent) {
    setAccessibleName(tr("日志行"));
    setFocusPolicy(Qt::StrongFocus);
    setFrameShape(QFrame::NoFrame);
    viewport()->setAutoFillBackground(true);
    viewport()->setBackgroundRole(QPalette::Base);
    empty_ = new QLabel(viewport());
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setStyleSheet("color:#61758b");
    empty_->setAttribute(Qt::WA_TransparentForMouseEvents);
    empty_->hide();
    verticalScrollBar()->setSingleStep(1);
}

int LogView::rowCount() const {
    return only_ && filter_ ? int(filter_->rows.size()) : data_ ? data_->size() : 0;
}

int LogView::source(int index) const {
    if (index < 0 || index >= rowCount()) return -1;
    return only_ && filter_ ? filter_->rows[index] : index;
}
int LogView::current() const { return source(cursor_); }
int LogView::indexOf(int row) const {
    if (!data_ || row < 0 || row >= data_->size()) return -1;
    if (!only_ || !filter_) return row;
    int i = positionOf(filter_->rows, row);
    return source(i) == row ? i : -1;
}

void LogView::setData(std::shared_ptr<const LogData> data, int anchor) {
    data_ = std::move(data);
    find_.reset();
    filter_.reset();
    rules_.clear();
    ranges_.clear();
    marks_.clear();
    cursor_ = anchor_ = -1;
    horizontalScrollBar()->setValue(0);
    geometryChanged();
    go(anchor);
}

void LogView::setFilter(std::shared_ptr<const SearchResult> result, const QList<Rule> &rules, bool only) {
    auto old = current();
    filter_ = std::move(result);
    rules_ = rules;
    only_ = only;
    geometryChanged();
    go(std::max(old, 0));
}

void LogView::setFind(std::shared_ptr<const SearchResult> result, const Rule &rule) {
    find_ = std::move(result);
    query_ = rule;
    refresh();
}
void LogView::setMarks(const QHash<int, quint8> &marks) {
    bool change = marks_.isEmpty() != marks.isEmpty();
    marks_ = marks;
    if (change) geometryChanged(); else refresh();
}
void LogView::setTextFont(const QFont &font, qreal zoom) {
    base_ = font;
    zoom_ = zoom;
    if (zoom_ != 0) base_.setPointSizeF(font.pointSizeF() + zoom_);
    geometryChanged();
}
int LogView::styleIndex(int row) const {
    if (!filter_) return -1;
    int pos = positionOf(filter_->rows, row);
    if (pos >= int(filter_->rows.size()) || filter_->rows[pos] != row) return -1;
    int id = filter_->colors[pos];
    return id >= 0 && id < rules_.size() ? id : -1;
}

QFont LogView::fontFor(int row) const {
    return styleFont(styleIndex(row));
}
int LogView::pageSize() const { return std::max(1, viewport()->height() / lineHeight_); }

void LogView::geometryChanged() {
    QFontMetrics fm(base_);
    int h = fm.height();
    int w = fm.horizontalAdvance('M');
    // Measure and paint with the exact same font, resolved once per rule.
    ruleFonts_.clear();
    ruleFonts_.reserve(rules_.size());
    for (const auto &r : std::as_const(rules_)) {
        ruleFonts_.append(r.displayFont(base_, zoom_));
        if (r.enabled && r.hasFont()) {
            QFontMetrics metric(ruleFonts_.last());
            h = std::max(h,metric.height());
            w = std::max(w,metric.horizontalAdvance('M'));
        }
    }
    lineHeight_ = h + 5;
    gutter_ = (marks_.isEmpty() ? 22 : 72) + fm.horizontalAdvance('0') *
        std::max(5, int(QString::number(data_ ? data_->size() : 0).size()));
    verticalScrollBar()->setRange(0, std::max(0, rowCount()-pageSize()));
    verticalScrollBar()->setPageStep(pageSize());
    qint64 width = data_ ? qint64(std::min(data_->maxLineBytes(), 131072)) * w : 0;
    int page = std::max(10,viewport()->width()-gutter_-20);
    horizontalScrollBar()->setRange(0, int(std::clamp<qint64>(width-page,0,INT_MAX)));
    horizontalScrollBar()->setPageStep(page);
    horizontalScrollBar()->setSingleStep(std::max(1, w * 4));
    refresh();
}

void LogView::refresh() {
    if (data_ && !rowCount()) {
#ifdef Q_OS_MACOS
        empty_->setText(data_->size() ? "没有命中的行，按 Cmd+Option+F 查看原文" : "文件为空");
#else
        empty_->setText(data_->size() ? "没有命中的行，按 Ctrl+H 查看原文" : "文件为空");
#endif
        empty_->setGeometry(viewport()->rect());
        empty_->show();
    } else empty_->hide();
    int start = verticalScrollBar()->value();
    int n = std::min((viewport()->height()+lineHeight_-1) / lineHeight_, rowCount()-start);
    while (pool_.size() < n) pool_.append(new LogRow(this));
    for (int i = 0; i < pool_.size(); ++i) {
        auto *label = pool_.at(i);
        if (i < n) {
            label->setGeometry(0, i*lineHeight_, viewport()->width(), lineHeight_);
            label->display(start + i);
            label->show();
        } else {
            label->hide();
        }
    }
}
void LogView::scrollContentsBy(int, int) { refresh(); }
void LogView::resizeEvent(QResizeEvent *event) {
    QAbstractScrollArea::resizeEvent(event);
    geometryChanged();
}
void LogView::focusInEvent(QFocusEvent *e) {
    QAbstractScrollArea::focusInEvent(e);
    emit activated();
}

bool LogView::selected(int i) const {
    auto it = ranges_.upperBound(i);
    return it != ranges_.cbegin() && (--it).value() >= i;
}
int LogView::selectionSize() const {
    int n = 0;
    for (auto i = ranges_.cbegin(); i != ranges_.cend(); ++i) n += i.value()-i.key()+1;
    return n;
}
void LogView::forSelection(const std::function<void(int)> &fn) const {
    for (auto i = ranges_.cbegin(); i != ranges_.cend(); ++i)
        for (int j=i.key(); j<=i.value(); ++j) fn(source(j));
}

void LogView::select(int index, Qt::KeyboardModifiers mods, bool center) {
    int count = rowCount();
    if (!count) {
        ranges_.clear();
        cursor_ = anchor_ = -1;
    } else {
        cursor_ = std::clamp(index,0,count-1);
        if (mods.testFlag(Qt::ShiftModifier) && anchor_ >= 0) {
            ranges_.clear();
            ranges_.insert(std::min(anchor_, cursor_), std::max(anchor_, cursor_));
        } else if (mods.testFlag(Qt::ControlModifier)) {
            anchor_ = cursor_;
            if (selected(cursor_)) {
                auto it = --ranges_.upperBound(cursor_);
                int a = it.key(), b = it.value();
                ranges_.erase(it);
                if (a < cursor_) ranges_.insert(a,cursor_-1);
                if (b > cursor_) ranges_.insert(cursor_+1,b);
            } else ranges_.insert(cursor_,cursor_);
        } else {
            anchor_ = cursor_;
            ranges_.clear();
            ranges_.insert(cursor_, cursor_);
        }
        auto *bar = verticalScrollBar();
        if (center) bar->setValue(cursor_ - pageSize()/2);
        else if (cursor_ < bar->value()) bar->setValue(cursor_);
        else if (cursor_ >= bar->value()+pageSize()) bar->setValue(cursor_-pageSize()+1);
    }
    refresh();
    emit cursorMoved(current());
}

void LogView::go(int original, bool center) {
    int i = only_ && filter_ ? positionOf(filter_->rows, original) : original;
    if (only_ && filter_ && i > 0 && (i == rowCount() ||
        original - source(i-1) < source(i)-original)) --i;
    select(i, {}, center);
}

void LogView::cycle(const std::vector<int> &rows, bool backwards, bool inclusive) {
    if (rows.empty() || !rowCount()) return;
    int first = positionOf(rows, current() + int(backwards == inclusive));
    int n = int(rows.size());
    for (int k = 0; k < n; ++k) {
        int i = backwards ? (qint64(first)+n-1-k)%n : (qint64(first)+k)%n;
        if (indexOf(rows[i]) >= 0) { go(rows[i]); return; }
    }
}

void LogView::selectAll() {
    if (!rowCount()) return;
    ranges_.clear();
    ranges_.insert(0,rowCount()-1);
    refresh();
    emit cursorMoved(current());
}
void LogView::copy(bool numbers) const {
    if (!selectionSize()) return;
    QString text;
    forSelection([&](int row) {
        if (numbers) text.append(QString::number(row+1)).append('\t');
        text += QString::fromUtf8(data_->line(row));
        text += '\n';
    });
    text.chop(1);
    QApplication::clipboard()->setText(text);
}
void LogView::mousePressEvent(QMouseEvent *e) {
    setFocus();
    if (e->button() != Qt::LeftButton) return;
    int i = verticalScrollBar()->value() + int(e->position().y()) / lineHeight_;
    if (i < rowCount()) select(i,e->modifiers());
}
void LogView::contextMenuEvent(QContextMenuEvent *e) {
    setFocus();
    const int top = verticalScrollBar()->value();
    const bool keyboard = e->reason() == QContextMenuEvent::Keyboard;
    const int index = keyboard ? cursor_ : top + e->pos().y()/lineHeight_;
    const int row = source(index);
    if (row >= 0) {
        if (!selected(index)) {
            select(index);
        } else if (cursor_ != index) {
            // Keep the selection for bulk actions, but target the clicked row.
            cursor_ = index;
            emit cursorMoved(row);
        }
    }
    QPoint pos = e->globalPos();
    if (keyboard) {
        const int offset = std::clamp(index - top, 0, std::max(0, pageSize()-1));
        pos = viewport()->mapToGlobal(QPoint(gutter_, offset*lineHeight_ + lineHeight_/2));
    }
    emit menuRequested(pos,row);
    e->accept();
}
void LogView::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && e->position().x() < gutter_) emit toggleMark(1);
}
void LogView::mouseMoveEvent(QMouseEvent *e) {
    if (e->buttons().testFlag(Qt::LeftButton) && anchor_ >= 0) {
        int y = int(e->position().y());
        select(verticalScrollBar()->value() + (y<0 ? -1 : y/lineHeight_), Qt::ShiftModifier);
    }
}
void LogView::wheelEvent(QWheelEvent *e) {
    if (e->modifiers().testFlag(Qt::ControlModifier)) {
        const int dy = e->angleDelta().y();
        if (dy) emit zoom(dy > 0 ? 1 : -1);
        e->accept();
    } else QAbstractScrollArea::wheelEvent(e);
}
void LogView::keyPressEvent(QKeyEvent *e) {
    auto mods = e->modifiers();
    bool shift = mods.testFlag(Qt::ShiftModifier);
    bool ctrl = mods.testFlag(Qt::ControlModifier);
    int key = e->key();
    if (e->matches(QKeySequence::Copy)) return copy();
    if (e->matches(QKeySequence::SelectAll)) return selectAll();
    if (key >= Qt::Key_1 && key <= Qt::Key_8)
        return ctrl ? emit toggleMark(key-Qt::Key_0) : emit cycleMark(key-Qt::Key_0,shift);
    if (key >= Qt::Key_A && key <= Qt::Key_Z && (!ctrl || shift) && !mods.testFlag(Qt::AltModifier))
        return ctrl ? emit toggleRule(key-Qt::Key_A) : emit cycleRule(key-Qt::Key_A,shift);
    if (key == Qt::Key_Space) {
        if (filter_) cycle(filter_->rows,shift);
        return;
    }
    int i = cursor_;
    switch (key) {
    case Qt::Key_Down: ++i; break;
    case Qt::Key_Up: --i; break;
    case Qt::Key_PageDown: i += pageSize(); break;
    case Qt::Key_PageUp: i -= pageSize(); break;
    case Qt::Key_Home: i = 0; break;
    case Qt::Key_End: i = rowCount()-1; break;
    default: return QAbstractScrollArea::keyPressEvent(e);
    }
    select(i, mods & Qt::ShiftModifier);
}
