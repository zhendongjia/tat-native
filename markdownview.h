#pragma once

#include "logdata.h"
#include "search.h"
#include <QWidget>

class QTextEdit;
class QLabel;
class QToolButton;

class MarkdownView final : public QWidget {
    Q_OBJECT
public:
    explicit MarkdownView(QWidget *parent = nullptr);
    void setSource(std::shared_ptr<const LogData> data, std::shared_ptr<const SearchResult> hits,
                   int original);
    void follow(int original);
    void setPointSize(qreal size);
    void setWrap(bool on);
    void copy();
    void selectAll();

signals:
    void zoom(int steps);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    int count() const;
    int source(int index) const;
    void showPage(int first);
    int previousPage(int end) const;
    std::shared_ptr<const LogData> data_;
    std::shared_ptr<const SearchResult> hits_;
    QTextEdit *text_;
    QWidget *pager_;
    QLabel *range_;
    QToolButton *previous_, *next_;
    int first_ = 0, end_ = 0;
    bool wrapCode_ = false;
};
