#pragma once
#include "logview.h"
#include <QMainWindow>
#include <QPointer>
#include <QTimer>

class QComboBox;
class QCheckBox;
class QLabel;
class QSplitter;
class QLineEdit;
class QToolButton;
class QStackedWidget;

class Window final : public QMainWindow {
    Q_OBJECT
public:
    explicit Window();
    ~Window() override;
    void openFile(const QString &path);
    void openRules(const QString &path);
    void openText(const QString &text);
    void setEncoding(const QString &encoding);
    void setAnsi(bool on);

protected:
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
    void closeEvent(QCloseEvent *) override;

private:
    void buildUi();
    void menus();
    void updateStatus();
    void updateTitle();
    void remember(const QString &key, const QString &path);
    void load(QString path, QByteArray buffer, bool preserve);
    void reload();
    void runFilters();
    void displayFiltered();
    void search(bool back, bool automatic = false);
    void navigateFind(bool back, bool automatic);
    void invalidateFind();
    void cycleRule(int idx, bool back);
    void changeMark(int number);
    void nextMark(int number, bool back);
    void chooseFont();
    void zoom(int steps);
    void jump();
    void exportLines();
    bool saveRules(bool as);
    bool confirmRules();
    Rule query() const;

    struct Job {
        std::shared_ptr<std::atomic_bool> stop;
        void cancel() { if (stop) *stop = true; stop.reset(); }
        ~Job() { cancel(); }
        template<class Work, class Done> void run(QObject *owner, Work work, Done done);
    } loadJob_, filterJob_, findJob_, cycleJob_, exportJob_;

    LogView *main_, *context_, *active_;
    FilterPanel *panel_;
    QStackedWidget *stack_;
    QSplitter *vertical_;
    QComboBox *encoding_, *syntax_;
    QCheckBox *ansi_;
    QLineEdit *find_;
    QToolButton *case_, *font_, *only_, *split_;
    QLabel *file_, *count_, *position_, *info_, *findInfo_, *notice_, *busy_;
    QTimer debounce_, filterDelay_;
    std::shared_ptr<LogData> data_;
    std::shared_ptr<SearchResult> filtered_, found_;
    QList<Rule> applied_;
    QString path_, tatPath_, previousEncoding_;
    QString pendingPath_;
    QByteArray pendingText_;
    bool pendingPreserve_ = false;
    QByteArray clipboard_;
    QHash<int,quint8> markers_;
    qint64 openMs_ = 0;
    bool dirty_ = false, previousAnsi_ = false;
};

// Finder sends file-open events to the application instead of the main window.
class DocumentEvents final : public QObject {
public:
    DocumentEvents();
    void attach(Window *window);
protected:
    bool eventFilter(QObject *target, QEvent *event) override;
private:
    void deliver(const QString &path);
    QPointer<Window> window_;
    QStringList pending_;
};
