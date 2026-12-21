#pragma once
#include "logview.h"
#include "rulefiles.h"
#include "markdownview.h"
#include <QMainWindow>
#include <QPointer>
#include <QTimer>
#include <optional>

class QComboBox;
class QCheckBox;
class QLabel;
class QSplitter;
class QLineEdit;
class QMimeData;
class QToolButton;
class QStackedWidget;
class QTemporaryDir;

class Window final : public QMainWindow {
    Q_OBJECT
public:
    explicit Window();
    ~Window() override;
    void openFile(const QString &path, bool automatic = true);
    void openRules(const QString &path);
    bool loadRules(const RuleLoad &load);
    void openDocuments(const QStringList &paths);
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
    struct Link {
        QString fragment;
        bool back = false;
    };
    struct Location {
        QString path;
        MarkdownView::Position position;
        int row;
        QHash<int,quint8> markers;
    };
    void load(QString path, QByteArray buffer, bool preserve, std::optional<Link> link = {});
    void followLink(const QUrl &url);
    void openAttachment(const QString &path, const QString &suffix, const QUrl &link);
    void saveLocation(MarkdownView::Position position);
    void goBack();
    void finishNavigation();
    void openMime(const QMimeData *mime);
    void reload();
    bool promptRules(const QStringList &paths);
    RuleBundle currentRules() const;
    void showRules(const RuleBundle &bundle, bool dirty = false);
    void autoLoadRules();
    void runFilters();
    void displayFiltered();
    void updateViews();
    void updatePreview();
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
    } loadJob_, filterJob_, findJob_, cycleJob_, exportJob_, attachmentJob_;

    LogView *main_, *context_, *active_;
    FilterPanel *panel_;
    QStackedWidget *stack_;
    QSplitter *vertical_, *pair_;
    MarkdownView *preview_;
    QToolButton *back_;
    QList<Location> history_;
    std::optional<Link> pendingLink_;
    std::optional<MarkdownView::Position> restorePosition_;
    QString heading_;
    std::shared_ptr<QTemporaryDir> attachments_;
    QComboBox *encoding_, *syntax_;
    QCheckBox *ansi_;
    QLineEdit *find_;
    QToolButton *case_, *font_, *only_, *split_, *wrap_, *markdown_;
    QLabel *file_, *count_, *position_, *info_, *findInfo_, *notice_, *busy_;
    QTimer debounce_, filterDelay_;
    std::shared_ptr<LogData> data_;
    std::shared_ptr<SearchResult> filtered_, found_;
    QList<Rule> applied_;
    QString path_, archivePath_, previousEncoding_;
    QStringList tatPaths_;
    std::optional<RuleBundle> beforeAuto_;
    bool combined_ = false, autoOnLoad_ = false;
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
    void deliver(const QStringList &paths);
    QPointer<Window> window_;
    QStringList pending_;
};
