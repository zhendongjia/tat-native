#include "logview.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QStyle>
#include <algorithm>
#include <bit>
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
    void display(int index, int part = 0) {
        index_ = index;
        part_ = part;
        int row = view_->source(index);
        auto text = view_->wrap_ ? view_->wrapped(index)->text() : view_->previewText(index);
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
        p.drawText(QRect(0,0,v.gutter_-10,v.lineHeight_), Qt::AlignVCenter | Qt::AlignRight,
                   part_ ? QString("↳") : QString::number(row_ + 1));
        p.setPen(QColor("#d9e3ed"));
        p.drawLine(v.gutter_-1, 0, v.gutter_-1, height());

        auto marks = v.marks_.value(row_);
        if (marks && !part_) {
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
        if (v.wrap_) {
            auto *layout = v.wrapped(index_);
            const int last = std::min(layout->lineCount(),part_ + (height()+v.lineHeight_-1)/v.lineHeight_);
            for (int n = part_; n < last; ++n) {
                auto line = layout->lineAt(n);
                line.draw(&p,QPointF(x,(n-part_)*v.lineHeight_ + (v.lineHeight_-line.height())/2));
            }
            return;
        }
        auto formats = v.formats(row_,text_);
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
    int index_ = -1, row_ = -1, part_ = 0;
};

QString LogView::previewText(int index) const {
    auto bytes = data_->line(source(index));
    // Keep pathological binary/no-newline input out of the font shaper.
    constexpr int preview = 128 * 1024;
    auto text = QString::fromUtf8(bytes.first(std::min<qsizetype>(bytes.size(),preview)));
    if (bytes.size() > preview) text += tr("  … [超长行，复制或导出可获取全文]");
    return text;
}

QList<QTextLayout::FormatRange> LogView::formats(int row, const QString &text) const {
    auto ranges = data_->formats(row);
    if (find_ && std::binary_search(find_->rows.begin(),find_->rows.end(),row)) {
        QTextCharFormat highlight;
        highlight.setBackground(QColor("#ffe28a"));
        highlight.setForeground(QColor("#34270a"));
        for (auto [start, size] : matchRanges(text,query_))
            ranges.append({start,size,highlight});
    }
    return ranges;
}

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
    layouts_.clear();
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

void LogView::setWrap(bool on) {
    if (wrap_ == on) return;
    const auto top = rowAt(verticalScrollBar()->value());
    wrap_ = on;
    extra_.clear();
    verticalScrollBar()->setValue(top);
    geometryChanged();
}

// A sparse Fenwick tree sums the extra lines in measured rows. Unseen rows
// count as one line, so resizing or scrolling never lays out the entire log.
qint64 LogView::visualStart(int index) const {
    qint64 start = index;
    if (!extra_.isEmpty())
        for (int i = index; i > 0; i &= i-1) start += extra_.value(i);
    return start;
}

int LogView::rowAt(qint64 visual) const {
    const unsigned count = rowCount();
    if (extra_.isEmpty()) return int(std::clamp<qint64>(visual,0,count));
    unsigned index = 0;
    for (unsigned step = std::bit_floor(count); step; step >>= 1) {
        const unsigned next = index + step;
        if (next > count) continue;
        const auto lines = step + extra_.value(next);
        if (lines <= visual) {
            index = next;
            visual -= lines;
        }
    }
    return int(index);
}

QTextLayout *LogView::wrapped(int index) {
    if (auto *layout = layouts_.object(index)) return layout;
    const int row = source(index);
    const auto &font = styleFont(styleIndex(row));
    const auto text = previewText(index);
    auto *layout = new QTextLayout(text,font);
    QTextOption options;
    options.setTabStopDistance(4 * QFontMetricsF(font).horizontalAdvance(' '));
    options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout->setTextOption(options);
    layout->setFormats(formats(row,text));
    layout->setCacheEnabled(true);
    layout->beginLayout();
    const int width = std::max(1,viewport()->width()-gutter_-20);
    while (true) {
        auto line = layout->createLine();
        if (!line.isValid()) break;
        line.setLineWidth(width);
    }
    layout->endLayout();
    const int lines = std::max(1,layout->lineCount());
    const auto delta = lines - (visualStart(index+1)-visualStart(index));
    if (delta) {
        for (unsigned i = index+1; i <= unsigned(rowCount()); i += i & -i)
            extra_[i] += delta;
    }
    layouts_.insert(index,layout,1 + text.size()/512);
    return layout;
}

void LogView::scrollToVisual(qint64 visual) {
    auto *bar = verticalScrollBar();
    QScopedValueRollback guard(refreshing_,true);
    bar->setRange(0,int(std::clamp<qint64>(visualStart(rowCount())-pageSize(),0,INT_MAX)));
    bar->setValue(int(std::clamp<qint64>(visual,0,bar->maximum())));
}

void LogView::geometryChanged() {
    const int top = rowAt(verticalScrollBar()->value());
    layouts_.clear();
    extra_.clear();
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
    scrollToVisual(top);
    verticalScrollBar()->setPageStep(pageSize());
    qint64 width = data_ ? qint64(std::min(data_->maxLineBytes(), 131072)) * w : 0;
    int page = std::max(10,viewport()->width()-gutter_-20);
    horizontalScrollBar()->setRange(0, wrap_ ? 0 : int(std::clamp<qint64>(width-page,0,INT_MAX)));
    horizontalScrollBar()->setPageStep(page);
    horizontalScrollBar()->setSingleStep(std::max(1, w * 4));
    refresh();
}

void LogView::refresh() {
    if (refreshing_ || (wrap_ && !isVisible())) return;
    QScopedValueRollback guard(refreshing_,true);
    if (data_ && !rowCount()) {
#ifdef Q_OS_MACOS
        empty_->setText(data_->size() ? "没有命中的行，按 Cmd+Option+F 查看原文" : "文件为空");
#else
        empty_->setText(data_->size() ? "没有命中的行，按 Ctrl+H 查看原文" : "文件为空");
#endif
        empty_->setGeometry(viewport()->rect());
        empty_->show();
    } else empty_->hide();
    auto *bar = verticalScrollBar();
    const int count = rowCount();
    // Dragging directly to the end must reveal the very last fragment.
    if (wrap_ && bar->maximum() && bar->value() == bar->maximum()) {
        for (int i = count-1; i >= 0 && visualStart(count)-visualStart(i+1) < pageSize(); --i)
            wrapped(i);
        scrollToVisual(visualStart(count));
    }
    const int start = rowAt(bar->value());
    int part = int(bar->value() - visualStart(start));
    int y = 0, used = 0;
    for (int i = start; i < count && y < viewport()->height(); ++i) {
        int lines = wrap_ ? std::max(1,wrapped(i)->lineCount()) : 1;
        if (used == pool_.size()) pool_.append(new LogRow(this));
        auto *label = pool_.at(used++);
        int height = (lines-part)*lineHeight_;
        if (wrap_) {
            // The label only paints visible fragments, even for one huge row.
            height = std::min(height,viewport()->height()-y);
        }
        label->setGeometry(0,y,viewport()->width(),height);
        label->display(i,part);
        label->show();
        y += height;
        part = 0;
    }
    for (int i = used; i < pool_.size(); ++i) pool_.at(i)->hide();
    if (wrap_) scrollToVisual(bar->value());
}
void LogView::scrollContentsBy(int, int) { refresh(); }
void LogView::showEvent(QShowEvent *event) {
    QAbstractScrollArea::showEvent(event);
    if (wrap_) refresh();
}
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
        if (wrap_ && isVisible()) {
            if (center || cursor_ < rowAt(bar->value()) || cursor_ > rowAt(bar->value()+pageSize()-1)) {
                for (int i = cursor_; i >= 0 && visualStart(cursor_)-visualStart(i) < pageSize(); --i)
                    wrapped(i);
            }
            const auto top = visualStart(cursor_);
            const auto end = visualStart(cursor_+1);
            if (center) scrollToVisual(top - std::max<qint64>(0,pageSize()-(end-top))/2);
            else if (end <= bar->value()) scrollToVisual(top);
            else if (top >= bar->value()+pageSize()) scrollToVisual(std::min(top,end-pageSize()));
        } else if (center) bar->setValue(cursor_ - pageSize()/2);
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
int LogView::indexAt(int y) const {
    const int step = y < 0 ? -1 : y/lineHeight_;
    return rowAt(qint64(verticalScrollBar()->value())+step);
}
void LogView::mousePressEvent(QMouseEvent *e) {
    setFocus();
    if (e->button() != Qt::LeftButton) return;
    int i = indexAt(int(e->position().y()));
    if (i < rowCount()) select(i,e->modifiers());
}
void LogView::contextMenuEvent(QContextMenuEvent *e) {
    setFocus();
    const int top = verticalScrollBar()->value();
    const bool keyboard = e->reason() == QContextMenuEvent::Keyboard;
    const int index = keyboard ? cursor_ : indexAt(e->pos().y());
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
        const int offset = int(std::clamp<qint64>(visualStart(index) - top, 0, pageSize()-1));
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
        select(indexAt(y),Qt::ShiftModifier);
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
    if (wrap_ && (key == Qt::Key_PageDown || key == Qt::Key_PageUp)) {
        auto *bar = verticalScrollBar();
        const int step = key == Qt::Key_PageDown ? pageSize() : -pageSize();
        const auto target = std::max<qint64>(0,qint64(bar->value())+step);
        bar->setValue(int(std::min<qint64>(target,bar->maximum())));
        select(rowAt(bar->value()),mods & Qt::ShiftModifier);
        return;
    }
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
    if (wrap_ && key == Qt::Key_End) verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    if (wrap_ && key == Qt::Key_Home) verticalScrollBar()->setValue(0);
}
