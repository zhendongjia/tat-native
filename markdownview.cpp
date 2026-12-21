#include "markdownview.h"

#include <QHBoxLayout>
#include <QAbstractTextDocumentLayout>
#include <QFontDatabase>
#include <QLabel>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextTable>
#include <QToolButton>
#include <QWheelEvent>
#include <algorithm>

namespace {
// Bound synchronous rich-text layout even when the source has millions of rows.
constexpr int pageLines = 5000;
constexpr int pageBytes = 512 * 1024;

QString headingId(const QString &text) {
    QString id;
    for (auto c : text.trimmed().toLower()) {
        if (c.isLetterOrNumber() || c.isMark() || c == '-' || c == '_') id += c;
        else if (c.isSpace()) id += '-';
    }
    return id;
}

class PreviewDocument final : public QTextDocument {
public:
    using QTextDocument::QTextDocument;
protected:
    // Never resolve paths or URLs supplied by a log, clipboard or archive.
    QVariant loadResource(int type, const QUrl &) override {
        if (type == ImageResource) {
            // A null image can make Qt retry the original path itself.
            QImage placeholder(14,12,QImage::Format_RGB32);
            placeholder.fill(QColor("#ccd8e6"));
            return placeholder;
        }
        return {};
    }
};
}

MarkdownView::MarkdownView(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(0);
    pager_ = new QWidget;
    auto *header = new QHBoxLayout(pager_);
    header->setContentsMargins(10,2,10,2);
    range_ = new QLabel;
    range_->setObjectName("markdownRange");
    header->addWidget(range_,1);
    previous_ = new QToolButton;
    previous_->setText("上一段");
    next_ = new QToolButton;
    next_->setText("下一段");
    header->addWidget(previous_);
    header->addWidget(next_);
    connect(previous_,&QToolButton::clicked,this,[this]{ showPage(previousPage(first_)); });
    connect(next_,&QToolButton::clicked,this,[this]{ showPage(end_); });
    pager_->hide();
    layout->addWidget(pager_);

    auto *browser = new QTextBrowser;
    // Keep all navigation in Window, including relative paths inside archives.
    browser->setOpenLinks(false);
    browser->setOpenExternalLinks(false);
    connect(browser,&QTextBrowser::anchorClicked,this,&MarkdownView::linkClicked);
    connect(browser,&QTextBrowser::highlighted,this,&MarkdownView::linkHovered);
    text_ = browser;
    text_->setObjectName("markdownPreview");
    text_->setAccessibleName("Markdown 预览");
    text_->setReadOnly(true);
    text_->setCursorWidth(0);
    text_->setAcceptDrops(false);
    text_->setTextInteractionFlags(Qt::TextBrowserInteraction | Qt::TextSelectableByKeyboard);
    text_->setFrameShape(QFrame::NoFrame);
    text_->setStyleSheet("QTextEdit {background:white; color:#203246; selection-background-color:#bfddff; selection-color:#102846;}");
    text_->setDocument(new PreviewDocument(text_));
    text_->document()->setDocumentMargin(22);
    text_->setUndoRedoEnabled(false);
    text_->viewport()->installEventFilter(this);
    layout->addWidget(text_);
    setFocusProxy(text_);
}

bool MarkdownView::eventFilter(QObject *object, QEvent *event) {
    if (event->type() == QEvent::Wheel) {
        auto *e = static_cast<QWheelEvent *>(event);
        if ((e->modifiers() & Qt::ControlModifier) && e->angleDelta().y()) {
            emit zoom(e->angleDelta().y() > 0 ? 1 : -1);
            e->accept();
            return true;
        }
    }
    return QWidget::eventFilter(object,event);
}

void MarkdownView::setPointSize(qreal size) {
    auto f = text_->document()->defaultFont();
    if (f.pointSizeF() == size) return;
    f.setPointSizeF(size);
    text_->document()->setDefaultFont(f);
}
void MarkdownView::setWrap(bool on) {
    if (wrapCode_ == on) return;
    wrapCode_ = on;
    if (!count()) return;
    QTextCursor edit(text_->document());
    edit.beginEditBlock();
    for (auto b = text_->document()->begin(); b.isValid(); b = b.next()) {
        auto fmt = b.blockFormat();
        if (!fmt.hasProperty(QTextFormat::BlockCodeFence)) continue;
        fmt.setNonBreakableLines(!on);
        edit.setPosition(b.position());
        edit.setBlockFormat(fmt);
    }
    edit.endEditBlock();
}
void MarkdownView::copy() { text_->copy(); }
void MarkdownView::selectAll() { text_->selectAll(); }
MarkdownView::Position MarkdownView::position() const {
    return {first_,text_->horizontalScrollBar()->value(),text_->verticalScrollBar()->value()};
}

void MarkdownView::restore(Position pos) {
    if (!count()) return;
    if (first_ != pos.first) showPage(std::clamp(pos.first,0,count()-1));
    text_->horizontalScrollBar()->setValue(pos.x);
    text_->verticalScrollBar()->setValue(pos.y);
}

bool MarkdownView::jumpToHeading(const QString &name) {
    if (name.isEmpty()) {
        restore({});
        return true;
    }
    const auto it = headings_.constFind(headingId(name));
    if (it == headings_.cend()) return false;
    auto *doc = text_->document();
    const auto block = doc->findBlock(it.value());
    text_->setTextCursor(QTextCursor(block));
    const auto bounds = doc->documentLayout()->blockBoundingRect(block);
    text_->verticalScrollBar()->setValue(qRound(bounds.top())-10);
    return true;
}

int MarkdownView::count() const { return hits_ ? int(hits_->rows.size()) : data_ ? data_->size() : 0; }
int MarkdownView::source(int i) const { return hits_ ? hits_->rows[i] : i; }

void MarkdownView::setSource(std::shared_ptr<const LogData> data,
                             std::shared_ptr<const SearchResult> hits, int original) {
    if (data_ == data && hits_ == hits) return;
    data_ = std::move(data);
    hits_ = std::move(hits);
    first_ = end_ = 0;
    headings_.clear();
    if (!count()) {
        text_->clear();
        text_->setPlaceholderText(hits_ ? "没有命中的行" : "文件为空");
        pager_->hide();
        return;
    }
    follow(original);
}

void MarkdownView::follow(int original) {
    if (!count()) return;
    int i = hits_ ? int(std::lower_bound(hits_->rows.begin(),hits_->rows.end(),original)-hits_->rows.begin())
                  : original;
    i = std::clamp(i,0,count()-1);
    if (i >= first_ && i < end_) return;
    // A jump near the end of a big log should put its target near the top.
    const int start = previousPage(i+1);
    showPage(start == 0 ? 0 : std::max(start,i - i%pageLines));
}

int MarkdownView::previousPage(int end) const {
    qint64 bytes = 0;
    int start = end;
    while (start > 0 && end-start < pageLines) {
        bytes += data_->line(source(start-1)).size()+1;
        if (bytes > pageBytes && start != end) break;
        --start;
    }
    return start;
}

void MarkdownView::showPage(int first) {
    first_ = end_ = first;
    QByteArray content;
    bool clipped = false;
    while (end_ < count() && end_-first_ < pageLines) {
        auto line = data_->line(source(end_));
        const auto room = pageBytes - content.size() - 1;
        if (line.size() > room) {
            if (end_ != first_) break;
            line.truncate(room);
            clipped = true;
        }
        content.append(line).append('\n');
        ++end_;
    }
    range_->setText(QString("原文第 %1–%2 行%3").arg(source(first_)+1).arg(source(end_-1)+1)
        .arg(clipped ? "    超长行仅预览开头，切回原文可复制全文" : ""));
    previous_->setEnabled(first_ > 0);
    next_->setEnabled(end_ < count());
    pager_->setVisible(first_ > 0 || end_ < count() || clipped);
    auto *doc = text_->document();
    doc->setLayoutEnabled(false);
    doc->setMarkdown(QString::fromUtf8(content),
                     QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)
                     | QTextDocument::MarkdownNoHTML);
    QTextCursor edit(doc);
    edit.beginEditBlock();
    headings_.clear();
    QHash<QString,int> duplicates;
    QTextCharFormat code;
#ifdef Q_OS_WIN
    code.setFontFamilies({"Consolas"});
#else
    code.setFontFamilies({QFontDatabase::systemFont(QFontDatabase::FixedFont).family()});
#endif
    code.setForeground(QColor("#1c476d"));
    for (auto b = doc->begin(); b.isValid(); b = b.next()) {
        auto fmt = b.blockFormat();
        edit.setPosition(b.position());
        if (edit.currentTable()) continue;
        if (fmt.hasProperty(QTextFormat::BlockCodeFence)) {
            fmt.setNonBreakableLines(!wrapCode_);
            fmt.setBackground(QColor("#eff4f9"));
            fmt.setLeftMargin(12);
            fmt.setLineHeight(135,QTextBlockFormat::ProportionalHeight);
            if (!b.previous().isValid() || !b.previous().blockFormat().hasProperty(QTextFormat::BlockCodeFence))
                fmt.setTopMargin(10);
            if (!b.next().isValid() || !b.next().blockFormat().hasProperty(QTextFormat::BlockCodeFence))
                fmt.setBottomMargin(10);
            edit.setPosition(b.position()+b.length()-1,QTextCursor::KeepAnchor);
            edit.setCharFormat(code);
        } else if (fmt.headingLevel()) {
            const auto base = headingId(b.text());
            QString id = base;
            while (headings_.contains(id)) id = base+"-"+QString::number(++duplicates[base]);
            headings_.insert(id,b.position());
            fmt.setTopMargin(b.position() ? 16 : 0);
            fmt.setBottomMargin(10);
        } else {
            fmt.setLineHeight(125,QTextBlockFormat::ProportionalHeight);
            fmt.setBottomMargin(b.textList() ? 3 : 8);
        }
        edit.setBlockFormat(fmt);
    }
    for (auto *child : doc->rootFrame()->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(child)) {
            auto fmt = table->format();
            fmt.setTopMargin(8);
            fmt.setBottomMargin(8);
            fmt.setCellPadding(6);
            fmt.setBorderCollapse(true);
            fmt.setBorder(1);
            fmt.setBorderBrush(QColor("#ccd8e6"));
            fmt.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            table->setFormat(fmt);
        }
    }
    edit.endEditBlock();
    doc->setLayoutEnabled(true);
    text_->setTextCursor(QTextCursor(doc));
    text_->verticalScrollBar()->setValue(0);
    text_->horizontalScrollBar()->setValue(0);
}
