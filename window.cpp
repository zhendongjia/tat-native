#include "window.h"
#include "bindings.h"
#include "archivelogs.h"

#include <QtWidgets>
#include <QFileOpenEvent>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

namespace {
QString number(qint64 n) { return QLocale(QLocale::English).toString(n); }

QString shortcutLabel(QString text) {
#ifdef Q_OS_MACOS
    // Command+H belongs to the system's Hide command.
    text.replace("Ctrl+H", "Cmd+Option+F");
    text.replace("Ctrl+", "Cmd+");
#endif
    return text;
}

QIcon glyph(QString name, QColor ink = QColor("#35506d")) {
    QPixmap pix(48,48);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.scale(2,2);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ink,1.75,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if (name == "open") {
        p.drawPolyline(QPolygonF{{3,17},{3,5},{9,5},{11,7},{20,7},{20,10}});
        p.drawPolygon(QPolygonF{{3,19},{6,10},{22,10},{19,19}});
    } else if (name == "reload") {
        p.drawArc(QRectF(4,4,16,16),52*16,296*16);
        p.drawPolyline(QPolygonF{{12,7},{18,7},{18,1.5}});
    } else if (name == "filter") {
        p.drawPolygon(QPolygonF{{3,5},{21,5},{14,13},{14,19},{10,21},{10,13}});
    } else if (name == "save") {
        p.drawPolygon(QPolygonF{{4,4},{16,4},{20,8},{20,20},{4,20}});
        p.drawRect(QRectF(8,13,8,7));
        p.drawLine(9,4,9,8);
    } else if (name == "split") {
        p.drawRoundedRect(QRectF(3,4,18,16),2,2);
        p.drawLine(12,4,12,20);
    } else if (name == "search") {
        p.drawEllipse(QRectF(4,4,12,12));
        p.drawLine(15,15,20,20);
    } else if (name == "plus") {
        p.drawLine(12,5,12,19);
        p.drawLine(5,12,19,12);
    } else if (name == "up" || name == "down") {
        if (name == "up") { p.translate(24,24); p.rotate(180); }
        p.drawPolyline(QPolygonF{{6,10},{12,16},{18,10}});
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#175ba7"));
        p.drawRoundedRect(QRectF(0,0,24,24),5,5);
        p.setPen(QPen(Qt::white,2.1,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(6,6,18,6);
        p.drawLine(6,12,14,12);
        p.setPen(QPen(QColor("#7ee6dc"),2.1,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(6,18,10,18);
    }
    p.end();
    pix.setDevicePixelRatio(2);
    return QIcon(pix);
}
QToolButton *button(QString text, QString icon, QString tip, bool check = false) {
    tip = shortcutLabel(tip);
    auto *b = new QToolButton;
    b->setText(text);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setCheckable(check);
    if (!icon.isEmpty()) b->setIcon(glyph(icon));
    b->setToolButtonStyle(icon.isEmpty() ? Qt::ToolButtonTextOnly :
        text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    b->setIconSize(QSize(18,18));
    return b;
}
QLabel *label(const char *id) {
    auto *l = new QLabel;
    l->setObjectName(id);
    l->setTextFormat(Qt::PlainText);
    return l;
}
}

template<class Work, class Done>
void Window::Job::run(QObject *owner, Work work, Done done) {
    cancel();
    stop = std::make_shared<std::atomic_bool>(false);
    using T = decltype(work(*stop));
    auto *watcher = new QFutureWatcher<T>(owner);
    QObject::connect(watcher, &QFutureWatcher<T>::finished, owner,
        [this, watcher, token=stop, done] {
            watcher->deleteLater();
            if (*token) return;
            stop.reset();
            done(watcher->result());
        });
    watcher->setFuture(QtConcurrent::run([token=stop, work] { return work(*token); }));
}

Window::Window() {
#ifdef Q_OS_WIN
    setFont(QFont("Microsoft YaHei UI", 9));
#endif
    setAcceptDrops(true);
    setWindowIcon(glyph("logo"));
    resize(1220,810);
    setMinimumSize(860,490);
    buildUi();
    menus();
    QSettings settings;
    restoreGeometry(settings.value("geometry").toByteArray());
    vertical_->restoreState(settings.value("panes").toByteArray());
    QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#ifdef Q_OS_WIN
    fixed.setFamily("Consolas");
#endif
    fixed.setPointSize(11);
    fixed = settings.value("logFont",fixed).value<QFont>();
    panel_->setLogFont(fixed);
    for (auto *v : {main_,context_}) v->setTextFont(fixed);
    wrap_->setChecked(settings.value("wordWrap",false).toBool());
    ansi_->setChecked(settings.value("ansiDefault",true).toBool());
    updateTitle();
    updateStatus();
}
Window::~Window() = default;

void Window::buildUi() {
    setStyleSheet(R"(
        QMainWindow, QMenuBar, QToolBar, QStatusBar { background: #f6f8fb; color:#243950; }
        QWidget#tools, QWidget#doc {background:#ffffff;}
        QMenuBar {padding: 3px 6px;}
        QMenuBar::item { padding: 4px 10px; }
        QMenuBar::item:selected { background:#e1ecf9; border-radius:4px; }
        QToolButton { padding:5px 7px; border-radius:4px; border:1px solid transparent; color:#253e5c; }
        QToolButton:disabled {color:#96a3b2;}
        QToolButton:hover {background:#e9eff7;}
        QToolButton:pressed, QToolButton:checked {background:#dcecff;color:#12599f;}
        QToolButton#primary {background:#1762ad;color:white;border:0;padding:7px 12px;}
        QToolButton#primary:hover {background:#124f90;}
        QToolButton#only:checked {background:#1762ad;color:white;}
        QLineEdit, QComboBox, QSpinBox {border:1px solid #c6d2de; border-radius:4px; padding:5px 7px; background:white; color:#21364d;}
        QComboBox {padding-right:20px;}
        QLineEdit:focus, QComboBox:focus {border-color:#2979c8;}
        QLineEdit#find[invalid="true"] {border-color:#b7471f;}
        QLabel#file {color:#173958;font-weight:bold;}
        QLabel#count, QLabel#findInfo, QLabel#info, QLabel#position, QLabel#busy {color:#486480;padding:2px 5px;}
        QLabel#alert {background:#fff1df;color:#903f17;padding:6px 13px;}
        QSplitter::handle {background:#d8e2ec;}
        QSplitter::handle:hover {background:#85b5e5;}
        QToolBar {border:0;padding:3px 7px;spacing:2px;}
        QToolBar::separator {background:#d6dfe9;width:1px;margin:6px;}
        QTreeWidget {border:none; background:white; color:#243950;alternate-background-color:#f7f9fc;outline:0;}
        QTreeWidget::item {padding:3px;}
        QTreeWidget::item:selected {background:#deecfd;color:#184e86;}
        QHeaderView::section {background:#f0f4f8; color:#506781;padding:5px 8px;border:0;border-bottom:1px solid #dbe5ee;}
        QStatusBar::item {border:0;}
        QStatusBar QComboBox {padding-top:2px;padding-bottom:2px;}
        QFrame#separator {background:#dce4ec;border:none;}
        QWidget#welcome {background:white;}
        QLabel#intro {color:#203d5b;font-size:19px;font-weight:bold;}
        QLabel#hint {color:#637991;}
    )");
    auto *root = new QWidget;
    setCentralWidget(root);
    auto *layout = new QVBoxLayout(root);
    layout->setSpacing(0);
    layout->setContentsMargins(0,0,0,0);
    auto bar = [&](const char *id) {
        auto *w = new QWidget;
        w->setObjectName(id);
        auto *row = new QHBoxLayout(w);
        row->setSpacing(5);
        row->setContentsMargins(10,6,10,6);
        layout->addWidget(w);
        auto *sep = new QFrame;
        sep->setObjectName("separator");
        sep->setFixedHeight(1);
        layout->addWidget(sep);
        return row;
    };
    auto *tools = bar("tools");
    auto *open = button("打开","open","打开日志  Ctrl+O");
    auto *refresh = button("","reload","重新加载  F5");
    auto *load = button("载入规则","filter","载入 .tat  Ctrl+L");
    auto *save = button("","save","保存规则  Ctrl+S");
    for (auto *b : {open,refresh,load,save}) tools->addWidget(b);
    tools->addSpacing(8);
    find_ = new QLineEdit;
    find_->setObjectName("find");
    find_->setAccessibleName("查找日志");
    find_->setPlaceholderText(shortcutLabel("查找日志   Ctrl+F"));
    find_->setClearButtonEnabled(true);
    find_->addAction(glyph("search"), QLineEdit::LeadingPosition);
    tools->addWidget(find_,1);
    syntax_ = new QComboBox;
    syntax_->setObjectName("syntax");
    syntax_->addItem("普通文本","");
    syntax_->addItem("PCRE2","pcre2");
    syntax_->addItem("POSIX ERE","extended");
    syntax_->addItem("POSIX BRE","basic");
    tools->addWidget(syntax_);
    case_ = button("Aa","","区分大小写",true);
    auto *up = button("","up","上一个  Shift+F3");
    auto *down = button("","down","下一个  F3");
    auto *add = button("转规则","plus","将查找内容添加为过滤规则");
    findInfo_ = label("findInfo");
    tools->addWidget(case_);
    tools->addWidget(findInfo_);
    tools->addWidget(up);
    tools->addWidget(down);
    tools->addWidget(add);
    auto *doc = bar("doc");
    doc->setContentsMargins(15,3,10,3);
    file_ = label("file");
    file_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    count_ = label("count");
    busy_ = label("busy");
    doc->addWidget(file_,1);
    doc->addWidget(busy_);
    doc->addWidget(count_);
    only_ = button("只看命中","filter","切换原文和过滤视图  Ctrl+H",true);
    only_->setObjectName("only");
    split_ = button("对照","split","右侧显示原文上下文  F6",true);
    split_->setObjectName("split");
    wrap_ = button("自动换行","","长行按窗口宽度换行  Alt+Z",true);
    wrap_->setObjectName("wordWrap");
    markdown_ = button("Markdown","","切换 Markdown 预览  Ctrl+Alt+M",true);
    markdown_->setObjectName("markdown");
    doc->addWidget(wrap_);
    doc->addWidget(markdown_);
    doc->addWidget(only_);
    doc->addWidget(split_);
    back_ = button("返回","","返回上一个 Markdown 位置  Alt+←");
    back_->setObjectName("markdownBack");
    back_->hide();
    doc->insertWidget(0,back_);
    connect(back_,&QToolButton::clicked,this,&Window::goBack);
    notice_ = label("alert");
    notice_->setWordWrap(true);
    notice_->hide();
    layout->addWidget(notice_);
    vertical_ = new QSplitter(Qt::Vertical);
    vertical_->setHandleWidth(4);
    vertical_->setChildrenCollapsible(false);
    stack_ = new QStackedWidget;
    auto *welcome = new QWidget;
    welcome->setObjectName("welcome");
    auto *box = new QVBoxLayout(welcome);
    box->setSpacing(12);
    auto *logo = new QLabel;
    logo->setPixmap(glyph("logo").pixmap(44,44));
    auto *title = label("intro");
    title->setText("打开日志开始分析");
    auto *hint = label("hint");
    hint->setText(shortcutLabel("拖入日志和 .tat 规则文件，或按 Ctrl+V 粘贴文本"));
    auto *choose = button("打开日志…","","选择日志文件");
    choose->setObjectName("primary");
    box->addStretch();
    for (QWidget *w : QList<QWidget *>{logo,title,hint,choose}) box->addWidget(w,0,Qt::AlignCenter);
    box->addStretch();
    stack_->addWidget(welcome);
    pair_ = new QSplitter;
    pair_->setHandleWidth(3);
    active_ = main_ = new LogView;
    main_->setObjectName("mainLog");
    context_ = new LogView;
    context_->setObjectName("contextLog");
    context_->setAccessibleName("原文对照");
    preview_ = new MarkdownView;
    pair_->addWidget(main_);
    pair_->addWidget(context_);
    pair_->addWidget(preview_);
    pair_->setChildrenCollapsible(false);
    context_->hide();
    preview_->hide();
    stack_->addWidget(pair_);
    vertical_->addWidget(stack_);
    panel_ = new FilterPanel;
    vertical_->addWidget(panel_);
    vertical_->setSizes({490,230});
    layout->addWidget(vertical_,1);

    position_ = label("position");
    info_ = label("info");
    encoding_ = new QComboBox;
    encoding_->setObjectName("encoding");
    for (auto name : LogData::encodings()) encoding_->addItem(name=="Auto" ? "自动编码" : name,name);
    ansi_ = new QCheckBox("ANSI 着色");
    ansi_->setObjectName("ansi");
    ansi_->setToolTip("解析 ANSI SGR 颜色，查找和导出仅使用正文。可在视图菜单设置启动默认值。");
    font_ = button("字体","","默认显示字体");
    statusBar()->addWidget(position_);
    statusBar()->addWidget(info_,1);
    statusBar()->addPermanentWidget(font_);
    statusBar()->addPermanentWidget(ansi_);
    statusBar()->addPermanentWidget(encoding_);
    connect(choose,&QToolButton::clicked,open,&QToolButton::click);
    connect(open,&QToolButton::clicked,this,[this]{
        QString p = QFileDialog::getOpenFileName(this,"打开日志",archivePath_.isEmpty() ? path_ : archivePath_,
            QString("日志、文本和压缩包 (*.log *.txt *.md *.MD *.markdown *.MARKDOWN *.out *.csv *.pl* *.rrzipped *.nav %1);;Markdown (*.md *.MD *.markdown *.MARKDOWN);;压缩包 (%1);;所有文件 (*)")
                .arg(archiveFilePatterns()));
        if (!p.isEmpty()) openFile(p);
    });
    open->setObjectName("open");
    connect(refresh,&QToolButton::clicked,this,&Window::reload);
    connect(load,&QToolButton::clicked,this,[this]{
        const auto paths = QFileDialog::getOpenFileNames(this,"载入规则（可多选）",tatPaths_.value(0),
                                                          "过滤规则 (*.tat);;所有文件 (*)");
        if (!paths.isEmpty()) promptRules(paths);
    });
    load->setObjectName("load");
    connect(save,&QToolButton::clicked,this,[this]{ saveRules(false); });
    connect(add,&QToolButton::clicked,this,[this]{ panel_->addRule(query()); });
    connect(font_,&QToolButton::clicked,this,&Window::chooseFont);
    connect(only_,&QToolButton::toggled,this,&Window::displayFiltered);
    connect(split_,&QToolButton::toggled,this,&Window::updateViews);
    connect(markdown_,&QToolButton::toggled,this,&Window::updateViews);
    connect(preview_,&MarkdownView::zoom,this,&Window::zoom);
    connect(preview_,&MarkdownView::linkClicked,this,&Window::followLink);
    connect(preview_,&MarkdownView::linkHovered,this,[this](const QUrl &url){
        if (!url.isEmpty()) statusBar()->showMessage(url.toDisplayString());
        else statusBar()->clearMessage();
    });
    connect(wrap_,&QToolButton::toggled,this,[this](bool on){
        QSettings().setValue("wordWrap",on);
        for (auto *v : {main_,context_}) v->setWrap(on);
        preview_->setWrap(on);
    });
    connect(ansi_,&QCheckBox::toggled,this,&Window::reload);
    connect(encoding_,&QComboBox::currentIndexChanged,this,&Window::reload);
    debounce_.setSingleShot(true);
    filterDelay_.setSingleShot(true);
    connect(find_,&QLineEdit::textChanged,this,&Window::invalidateFind);
    connect(case_,&QToolButton::toggled,this,&Window::invalidateFind);
    connect(syntax_,&QComboBox::currentIndexChanged,this,&Window::invalidateFind);
    connect(&debounce_,&QTimer::timeout,this,[this]{ search(false,true); });
    connect(find_,&QLineEdit::returnPressed,this,[this]{
        search(QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier));
    });
    connect(up,&QToolButton::clicked,this,[this]{ search(true); });
    connect(down,&QToolButton::clicked,this,[this]{ search(false); });
    connect(&filterDelay_,&QTimer::timeout,this,&Window::runFilters);
    connect(panel_,&FilterPanel::changed,this,[this]{
        beforeAuto_.reset();
        autoOnLoad_ = false;
        dirty_ = true;
        updateTitle();
        cycleJob_.cancel();
        filterJob_.cancel();
        filterDelay_.start(60);
    });
    for (auto *v : {main_,context_}) {
        connect(v,&LogView::activated,this,[this,v]{ active_ = v; updateStatus(); });
        connect(v,&LogView::cursorMoved,this,[this,v](int row){
            if (v == main_ && split_->isChecked() && row >= 0) {
                if (markdown_->isChecked()) preview_->follow(row);
                else context_->go(row);
            }
            updateStatus();
        });
        connect(v,&LogView::toggleMark,this,&Window::changeMark);
        connect(v,&LogView::cycleMark,this,&Window::nextMark);
        connect(v,&LogView::zoom,this,&Window::zoom);
        connect(v,&LogView::toggleRule,panel_,&FilterPanel::toggleRule);
        connect(v,&LogView::cycleRule,this,&Window::cycleRule);
    }
}

void Window::updateViews() {
    const bool md = markdown_->isChecked(), split = split_->isChecked();
    split_->setToolTip(md ? "并排查看原文与 Markdown 预览  F6" : "右侧显示原文上下文  F6");
    main_->setVisible(!md || split);
    context_->setVisible(!md && split);
    preview_->setVisible(md);
    if (split) {
        pair_->setSizes(md ? QList<int>{1,0,1} : QList<int>{1,1,0});
        if (!md) context_->go(main_->current());
    }
    active_ = main_;
    updatePreview();
    if (md && !split) preview_->setFocus();
    else main_->setFocus();
    updateStatus();
}

void Window::updatePreview() {
    const bool md = markdown_->isChecked();
    preview_->setSource(md ? data_ : nullptr, md && main_->filtered() ? filtered_ : nullptr,main_->current());
}

void Window::menus() {
    auto *fileMenu = menuBar()->addMenu("文件(&F)");
    auto *edit = menuBar()->addMenu("编辑(&E)");
    auto *view = menuBar()->addMenu("视图(&V)");
    auto *rules = menuBar()->addMenu("规则(&R)");
    auto *marks = menuBar()->addMenu("标记(&M)");
    auto *help = menuBar()->addMenu("帮助(&H)");
    auto item = [this](QMenu *menu, QString title, QKeySequence keys, auto callback) {
        auto *action = menu->addAction(title);
        action->setShortcut(keys);
        connect(action,&QAction::triggered,this,callback);
        return action;
    };
    item(fileMenu,"打开日志…",QKeySequence::Open,[this]{ findChild<QToolButton*>("open")->click(); });
    auto *other = item(fileMenu,"从当前压缩包另选文件…",{},[this]{
        if (!archivePath_.isEmpty()) openFile(archivePath_);
    });
    connect(fileMenu,&QMenu::aboutToShow,this,[this,other]{other->setEnabled(!archivePath_.isEmpty());});
    item(fileMenu,"重新加载",Qt::Key_F5,&Window::reload);
    item(fileMenu,"导出当前视图…",QKeySequence("Ctrl+E"),&Window::exportLines);
    item(fileMenu,"载入规则…",QKeySequence("Ctrl+L"),[this]{ findChild<QToolButton*>("load")->click(); });
    item(fileMenu,"保存规则",QKeySequence::Save,[this]{saveRules(false);});
    item(fileMenu,"规则另存为…",QKeySequence("F12"),[this]{saveRules(true);});
    for (const auto &key : {QString("logs"),QString("rules")}) {
        auto *recent = fileMenu->addMenu(key=="logs" ? "最近日志" : "最近规则");
        connect(recent,&QMenu::aboutToShow,this,[this,recent,key]{
            recent->clear();
            for (auto &path : QSettings().value(key).toStringList())
                recent->addAction(QDir::toNativeSeparators(path),this,[this,path,key]{
                    if (key=="logs") openFile(path); else promptRules({path});
                });
            if (recent->isEmpty()) recent->addAction("暂无记录")->setEnabled(false);
        });
    }
    item(fileMenu,"关闭",QKeySequence::Close,&QWidget::close);
    auto *copy = item(edit,"复制选中行",QKeySequence::Copy,[this]{
        if (preview_->isAncestorOf(focusWidget())) preview_->copy();
        else active_->copy();
    });
    item(edit,"粘贴为日志",QKeySequence::Paste,[this]{
        if (auto *e = qobject_cast<QLineEdit *>(focusWidget())) e->paste();
        else openMime(QApplication::clipboard()->mimeData());
    });
    auto *all = item(edit,"全选日志",QKeySequence::SelectAll,[this]{
        if (preview_->isAncestorOf(focusWidget())) preview_->selectAll();
        else active_->selectAll();
    });
    auto *find = item(edit,"查找",QKeySequence::Find,[this]{find_->setFocus(); find_->selectAll();});
    item(edit,"查找下一个",Qt::Key_F3,[this]{search(false);});
    item(edit,"查找上一个",QKeySequence("Shift+F3"),[this]{search(true);});
    auto *go = item(edit,"跳到原始行…",QKeySequence("Ctrl+G"),&Window::jump);
    auto toggle = [&](QString title, QKeySequence key, QAbstractButton *b) {
        auto *a = item(view,title,key,[b]{b->toggle();});
        a->setCheckable(true);
        connect(b,&QAbstractButton::toggled,a,&QAction::setChecked);
        a->setChecked(b->isChecked());
        return a;
    };
#ifdef Q_OS_MACOS
    auto *hits = toggle("只看命中",QKeySequence("Ctrl+Alt+F"),only_);
#else
    auto *hits = toggle("只看命中",QKeySequence("Ctrl+H"),only_);
#endif
    auto *compare = toggle("原文对照",Qt::Key_F6,split_);
    auto *wrap = toggle("自动换行",QKeySequence("Alt+Z"),wrap_);
    auto *markdown = toggle("Markdown 预览",QKeySequence("Ctrl+Alt+M"),markdown_);
    item(view,"返回上一个 Markdown 位置",QKeySequence("Alt+Left"),&Window::goBack);
    auto *autoPreview = view->addAction("打开 .md 和 .markdown 时自动预览");
    autoPreview->setObjectName("markdownAuto");
    autoPreview->setCheckable(true);
    autoPreview->setChecked(QSettings().value("markdownAuto",false).toBool());
    connect(autoPreview,&QAction::toggled,this,[](bool on){ QSettings().setValue("markdownAuto",on); });
    view->addSeparator();
    item(view,"默认日志字体…",{},&Window::chooseFont);
    item(view,"放大",QKeySequence::ZoomIn,[this]{zoom(1);});
    item(view,"缩小",QKeySequence::ZoomOut,[this]{zoom(-1);});
    item(view,"恢复默认字号",QKeySequence("Ctrl+0"),[this]{
        for (auto *v : {main_,context_}) v->setTextFont(panel_->logFont());
        updateStatus();
    });
    toggle("当前窗口按 ANSI 着色",{},ansi_);
    auto *startup = view->addAction("启动时默认启用 ANSI 着色");
    startup->setObjectName("ansiDefault");
    startup->setCheckable(true);
    startup->setChecked(QSettings().value("ansiDefault",true).toBool());
    connect(startup,&QAction::toggled,this,[](bool on){ QSettings().setValue("ansiDefault",on); });
    item(rules,"按文件名自动载入…",{},[this]{
        if (configureFileRules(this,path_) && data_ && !path_.isEmpty()) {
            autoLoadRules();
            runFilters();
        }
    })->setObjectName("fileRulesSettings");
    item(rules,"载入规则文件…",{},[this]{ findChild<QToolButton*>("load")->click(); });
    rules->addSeparator();
    item(rules,"新增规则…",QKeySequence("Ctrl+N"),[this]{panel_->addRule(query());});
    item(rules,"全部停用",{},[this]{panel_->disableAll();});
    item(rules,"清空规则…",{},[this]{
        if (!confirmRules()) return;
        beforeAuto_.reset();
        autoOnLoad_ = false;
        showRules({});
        runFilters();
    });
    QList<QAction *> markActions;
    for (int i = 1; i <= 8; ++i)
        markActions << item(marks,QString("切换标记 %1").arg(i),QKeySequence(QString("Ctrl+%1").arg(i)),[this,i]{changeMark(i);});
    for (auto *v : {main_,context_}) {
        connect(v,&LogView::menuRequested,this,[=,this](QPoint pos, int row) {
            active_ = v;
            QMenu menu(this);
            // A background load or a filter finishing can replace the selection.
            connect(v,&LogView::cursorMoved,&menu,&QMenu::close);
            if (row >= 0) {
                menu.addAction(copy);
                menu.addAction("复制并附原行号",v,[v]{v->copy(true);});
                menu.addAction("复制原行号",this,[row]{
                    QApplication::clipboard()->setText(QString::number(row+1));
                });
                menu.addAction(all);
                menu.addSeparator();
                auto line = [doc=data_,row]{return QString::fromUtf8(doc->line(row));};
                menu.addAction("查找此行内容",this,[this,line,find]{
                    syntax_->setCurrentIndex(0);
                    find_->setText(line());
                    find->trigger();
                });
                auto addRule = [this,line](bool exclude) {
                    Rule rule;
                    rule.text = line();
                    rule.excluding = exclude;
                    panel_->addRule(rule);
                };
                menu.addAction("添加包含规则…",this,[addRule]{addRule(false);});
                menu.addAction("添加排除规则…",this,[addRule]{addRule(true);});
                menu.addMenu("标记选中行")->addActions(markActions);
            } else {
                if (v->rowCount()) menu.addAction(all);
                menu.addAction(find);
            }
            menu.addAction(go);
            menu.addSeparator();
            menu.addActions({hits,compare,wrap,markdown});
            menu.exec(pos);
        });
    }
    item(marks,"清除全部标记",{},[this]{
        markers_.clear();
        for (auto *v : {main_,context_}) v->setMarks(markers_);
        runFilters();
    });
#ifdef Q_OS_MACOS
    QDir examples(QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../Resources/examples"));
#else
    QDir examples(QCoreApplication::applicationDirPath() + "/examples");
#endif
    if (examples.exists("thread.txt") && examples.exists("thread.tat")) {
        item(help,"在新窗口中查看线程追踪示例",{},[this,examples]{
            if (!QProcess::startDetached(QCoreApplication::applicationFilePath(),
                    {examples.filePath("thread.txt"),examples.filePath("thread.tat")}))
                QMessageBox::warning(this,"示例","示例窗口启动失败。");
        });
    }
    item(help,"快捷键与变量用法",Qt::Key_F1,[this]{
        QMessageBox::information(this,"使用说明",shortcutLabel(
            "Ctrl+L 多选 .tat，默认替换，也可合并。可在规则菜单配置按文件名自动载入。\n"
            "Ctrl+滚轮缩放正文，Ctrl+0 恢复。Ctrl+H 切换命中和原文，F6 对照原文。\n"
            "Alt+Z 自动换行，Ctrl+Alt+M 预览 Markdown，预览时 F6 并排查看原文。\n"
            "Space / Shift+Space 跳转命中。A–Z 跳到对应规则，Ctrl+Shift+字母切换规则。\n"
            "Ctrl+1–8 添加或取消标记，数字键前往同类标记。按 Shift 反向。\n\n"
            "跟踪同一线程（PCRE2）\n"
            "1. 用 START tid=(\\d+) 匹配起点，变量名填 tid，捕获组为 1，选「仅赋值」。\n"
            "2. 后续规则填 tid=$" "{tid}\\b.*ERROR，可跨行跟踪该线程。\n"
            "默认跟随最近捕获，勾选「锁定首次命中」可固定线程。变量按规则序号、原文行序生效，值按原文转义。\n\n"
            "新增语法、字体和变量使用扩展属性，建议另存为新的 .tat。"));
    });
    new QShortcut(QKeySequence(Qt::Key_Escape),this,[this]{
        if (find_->hasFocus() || !find_->text().isEmpty()) {
            find_->clear(); main_->setFocus();
        } else notice_->hide();
    });
}

void Window::updateTitle() {
    QString name = path_.isEmpty() ? (data_ ? "剪贴板" : "未打开日志") : QFileInfo(path_).fileName();
    if (!archivePath_.isEmpty()) name += "  ·  " + QFileInfo(archivePath_).fileName();
    QStringList names;
    for (const auto &path : tatPaths_) names << QFileInfo(path).fileName();
    QString filters = names.join(" + ");
    if (combined_) filters.prepend("合并 · ");
    if (dirty_) filters += " *";
    file_->setText(name + (filters.isEmpty() ? "" : "    /    " + filters));
    file_->setToolTip(QDir::toNativeSeparators(path_ + "\n" + tatPaths_.join('\n')));
    setWindowTitle(file_->text() + "  —  TAT Native");
}

void Window::updateStatus() {
    auto font = main_->textFont();
    preview_->setPointSize(font.pointSizeF());
    font_->setText(QString("%1   %2 pt").arg(font.family()).arg(font.pointSizeF()));
    busy_->setText(loadJob_.stop ? "读取中…" : filterJob_.stop ? "过滤中…" :
                   exportJob_.stop ? "导出中…" : cycleJob_.stop ? "定位中…" : "");
    if (!data_) {
        position_->setText("就绪");
        return;
    }
    count_->setText(filtered_ ? QString("%1 命中   /   %2 行").arg(number(filtered_->rows.size()), number(data_->size()))
                              : number(data_->size()) + " 行");
    position_->setText((active_->current() < 0 ? "无可见行" : "行 " + number(active_->current()+1)) +
                       (active_->selectionSize() > 1 ? "    选中 " + number(active_->selectionSize()) : ""));
    if (markdown_->isChecked() && !split_->isChecked()) position_->setText("Markdown 预览");
    QString timings = QString("打开 %1 ms").arg(openMs_);
    if (filtered_) timings += QString("   过滤 %1 ms").arg(filtered_->elapsedMs);
    info_->setText(QString("%1   %2   %3").arg(QLocale().formattedDataSize(data_->bytes()),data_->encoding(),timings));
    if (data_->replacements()) info_->setText(info_->text()+"   替换字符 "+number(data_->replacements()));
}

void Window::remember(const QString &key, const QString &path) {
    QSettings settings;
    auto paths = settings.value(key).toStringList();
    paths.removeAll(path);
    paths.prepend(path);
    settings.setValue(key, paths.mid(0,10));
}

void Window::setEncoding(const QString &name) {
    int i = encoding_->findData(name,Qt::UserRole,Qt::MatchFixedString);
    if (i>=0) encoding_->setCurrentIndex(i);
}
void Window::setAnsi(bool enabled) { ansi_->setChecked(enabled); }
void Window::openFile(const QString &path, bool automatic) {
    autoOnLoad_ = automatic;
    load(QDir::fromNativeSeparators(path),{},false);
}
void Window::openText(const QString &text) {
    if (text.isEmpty()) return;
    autoOnLoad_ = true;
    load({},text.toUtf8(),false);
}
void Window::reload() {
    if (loadJob_.stop) load(pendingPath_,pendingText_,pendingPreserve_,pendingLink_);
    else if (data_) load(path_,clipboard_,true);
}

void Window::load(QString path, QByteArray buffer, bool preserve, std::optional<Link> link) {
    struct Loaded {
        std::shared_ptr<LogData> data;
        QString error, archive;
        QStringList entries;
        qint64 ms;
    };
    auto enc = path.isEmpty() ? QString("UTF-8") : encoding_->currentData().toString();
    bool ansi = ansi_->isChecked();
    pendingPath_ = path;
    pendingText_ = buffer;
    pendingPreserve_ = preserve;
    pendingLink_ = link;
    attachmentJob_.cancel();
    notice_->hide();
    loadJob_.run(this,[=](const auto &stop) {
        QElapsedTimer timer;
        timer.start();
        Loaded result;
        result.archive = containingArchive(path);
        if (!result.archive.isEmpty() || isArchivePath(path)) {
            const bool inside = !result.archive.isEmpty();
            auto archive = readArchiveLog(inside ? result.archive : path,
                inside ? path.mid(result.archive.size()+1) : QString(),stop);
            result.entries = std::move(archive.entries);
            result.error = archive.error;
            if (result.entries.isEmpty() && result.error.isEmpty() && !stop)
                result.data = LogData::fromBytes(std::move(archive.bytes),enc,ansi,stop,result.error);
        } else {
            result.data = path.isEmpty() ? LogData::fromBytes(buffer,enc,ansi,stop,result.error)
                                         : LogData::open(path,enc,ansi,stop,result.error);
        }
        result.ms = timer.elapsed();
        return result;
    },[=,this](Loaded result) {
        pendingText_.clear();
        if (!result.entries.isEmpty()) {
            updateStatus();
            const auto entry = chooseArchiveLog(this,path,result.entries);
            if (!entry.isEmpty()) load(path + "/" + entry,{},false,link);
            return;
        }
        if (!result.data) {
            notice_->setText("打开失败    " + result.error);
            notice_->show();
            if (data_) {
                QSignalBlocker a(ansi_), b(encoding_);
                setEncoding(previousEncoding_);
                setAnsi(previousAnsi_);
            }
            updateStatus();
            return;
        }
        int anchor = preserve ? active_->current() : 0;
        // Only commit navigation once the destination was successfully read.
        restorePosition_.reset();
        heading_.clear();
        if (link && link->back) {
            const auto previous = history_.takeLast();
            restorePosition_ = previous.position;
            anchor = previous.row;
            markers_ = previous.markers;
        } else if (link) {
            saveLocation(preview_->position());
            heading_ = link->fragment;
        } else if (!preserve) {
            history_.clear();
        }
        back_->setVisible(!history_.isEmpty());
        previousEncoding_ = encoding_->currentData().toString();
        previousAnsi_ = ansi;
        clipboard_ = buffer;
        path_ = path;
        archivePath_ = result.archive;
        if (!path.isEmpty()) remember("logs",path);
        encoding_->setEnabled(!path.isEmpty());
        if (!preserve && !(link && link->back)) markers_.clear();
        else markers_.removeIf([&](auto it){return it.key() >= result.data->size();});
        cycleJob_.cancel();
        data_ = std::move(result.data);
        openMs_ = result.ms;
        filtered_.reset();
        stack_->setCurrentIndex(1);
        for (auto *v : {main_,context_}) {
            v->setData(data_,std::max(anchor,0));
            v->setMarks(markers_);
        }
        if (!preserve) {
            const auto suffix = QFileInfo(path).suffix().toLower();
            const bool asMarkdown = suffix == "md" || suffix == "markdown";
            markdown_->setChecked((link && link->back) || (asMarkdown &&
                                  (link || QSettings().value("markdownAuto",false).toBool())));
        }
        if (main_->isHidden()) preview_->setFocus();
        else main_->setFocus();
        if (!preserve && autoOnLoad_) autoLoadRules();
        autoOnLoad_ = false;
        updateTitle();
        runFilters();
        updatePreview();
        invalidateFind();
    });
    updateStatus();
}

void Window::saveLocation(MarkdownView::Position position) {
    if (history_.size() >= 64) history_.removeFirst();
    history_.append({path_,position,main_->current(),markers_});
    back_->show();
}

void Window::goBack() {
    if (history_.isEmpty() || loadJob_.stop) return;
    const auto previous = history_.last();
    if (previous.path == path_) {
        history_.removeLast();
        back_->setVisible(!history_.isEmpty());
        markdown_->setChecked(true);
        preview_->restore(previous.position);
        return;
    }
    autoOnLoad_ = true;
    load(previous.path,{},false,Link{{},true});
}

void Window::finishNavigation() {
    if (restorePosition_) {
        preview_->restore(*restorePosition_);
        restorePosition_.reset();
    } else if (!heading_.isEmpty()) {
        if (markdown_->isChecked()) {
            if (!preview_->jumpToHeading(heading_))
                statusBar()->showMessage("当前预览中找不到标题    "+heading_,5000);
        } else if (heading_.startsWith('L',Qt::CaseInsensitive)) {
            const auto line = heading_.mid(1).toInt();
            if (line > 0 && line <= data_->size()) main_->go(line-1);
        }
        heading_.clear();
    }
}

void Window::followLink(const QUrl &url) {
    if (!data_ || loadJob_.stop) return;
    const auto reject = [this] {
        statusBar()->showMessage("无法打开此链接，请检查地址或文件路径。",5000);
    };
    if (!url.isValid()) return reject();
    if (url.scheme() == "https" || url.scheme() == "http") {
        if (url.host().isEmpty() || !url.userInfo().isEmpty() || !QDesktopServices::openUrl(url))
            reject();
        return;
    }
    if (!url.authority().isEmpty() || (!url.isRelative() && !url.isLocalFile())) return reject();
    QString name = url.isLocalFile() ? url.toLocalFile() : url.path(QUrl::FullyDecoded);
    name.replace('\\','/');
    const auto fragment = url.fragment(QUrl::FullyDecoded);
    if (name.isEmpty() && url.hasFragment()) {
        const auto before = preview_->position();
        if (preview_->jumpToHeading(fragment)) saveLocation(before);
        else statusBar()->showMessage("当前预览中找不到标题    "+fragment,5000);
        return;
    }
    if (name.isEmpty() || name.contains(QChar::Null) || name.startsWith("//")) return reject();
    QString target;
    if (!archivePath_.isEmpty()) {
        // Resolve the member independently of the container. Never let a link
        // supplied by an archive fall through to the host filesystem.
        if (url.isLocalFile() || name.contains(':')) return reject();
        const auto member = path_.mid(archivePath_.size()+1);
        const auto relative = name.startsWith('/') ? name.mid(1) :
                              member.left(member.lastIndexOf('/')+1)+name;
        const auto clean = QDir::cleanPath(relative);
        if (clean == ".." || clean.startsWith("../") || clean == "." || clean.startsWith('/'))
            return reject();
        target = archivePath_+"/"+clean;
    } else {
        if (path_.isEmpty()) {
            statusBar()->showMessage("剪贴板文本没有文件目录，无法定位本地文件。",5000);
            return;
        }
        if (!url.isLocalFile() && name.contains(':')) return reject();
        target = QDir::cleanPath(QFileInfo(path_).absoluteDir().absoluteFilePath(name));
    }
    const auto suffix = QFileInfo(target).suffix().toLower();
    if (suffix == "html" || suffix == "htm" || suffix == "png" || suffix == "jpg" ||
        suffix == "jpeg" || suffix == "gif" || suffix == "webp" || suffix == "bmp") {
        openAttachment(target,suffix,url);
        return;
    }
    // Other files, including scripts, are read as text and never executed.
    autoOnLoad_ = true;
    load(target,{},false,Link{fragment});
}

void Window::openAttachment(const QString &path, const QString &suffix, const QUrl &link) {
    if (suffix == "html" || suffix == "htm") {
        QMessageBox box(QMessageBox::Question,"打开 HTML 页面",
            "此页面可能包含脚本。确认信任来源并在浏览器中打开？\n\n"+QDir::toNativeSeparators(path),
            QMessageBox::Open | QMessageBox::Cancel,this);
        box.setTextFormat(Qt::PlainText);
        box.setDefaultButton(QMessageBox::Cancel);
        if (box.exec() != QMessageBox::Open) return;
    }
    const auto archive = archivePath_;
    if (!archive.isEmpty() && !attachments_) attachments_ = std::make_shared<QTemporaryDir>();
    statusBar()->showMessage("正在打开附件…");
    attachmentJob_.run(this,[archive,path,suffix,dir=attachments_](const auto &stop) -> QString {
        if (archive.isEmpty()) {
            const QFileInfo file(path);
            return file.isFile() && !file.isSymLink() ? file.absoluteFilePath() : QString{};
        }
        if (!dir->isValid()) return {};
        auto file = readArchiveLog(archive,path.mid(archive.size()+1),stop);
        if (!file.error.isEmpty() || stop) return {};
        // Never use an archive-controlled filename on disk.
        QTemporaryFile temp(dir->filePath("preview-XXXXXX."+suffix));
        if (!temp.open() || temp.write(file.bytes) != file.bytes.size() || !temp.flush() || stop)
            return {};
        temp.setAutoRemove(false);
        return temp.fileName();
    },[this,link](const QString &file){
        statusBar()->clearMessage();
        auto url = QUrl::fromLocalFile(file);
        if (link.hasFragment()) url.setFragment(link.fragment(QUrl::FullyEncoded));
        if (link.hasQuery()) url.setQuery(link.query(QUrl::FullyEncoded));
        if (file.isEmpty() || !QDesktopServices::openUrl(url))
            statusBar()->showMessage("附件不存在或系统无法打开此文件。",5000);
    });
}

void Window::openRules(const QString &path) {
    loadRules({{path}});
}

RuleBundle Window::currentRules() const {
    RuleBundle state{panel_->filters(),tatPaths_,combined_};
    state.filters.only = only_->isChecked();
    return state;
}

void Window::showRules(const RuleBundle &bundle, bool dirty) {
    cycleJob_.cancel();
    panel_->setFilters(bundle.filters);
    tatPaths_ = bundle.paths;
    combined_ = bundle.combined;
    dirty_ = dirty;
    only_->setChecked(bundle.filters.only);
    updateTitle();
}

bool Window::promptRules(const QStringList &paths) {
    RuleLoad load{paths};
    return chooseRuleLoad(this,load) && loadRules(load);
}

bool Window::loadRules(const RuleLoad &load) {
    if (load.paths.isEmpty()) return false;
    RuleBundle next = load.merge ? currentRules() : RuleBundle{};
    QString error;
    if (!next.append(load.paths,error)) {
        notice_->setText("载入失败    " + error);
        notice_->show();
        return false;
    }
    if (!load.merge && !confirmRules()) return false;
    beforeAuto_.reset();
    autoOnLoad_ = false;
    showRules(next,load.merge && dirty_);
    for (const auto &path : load.paths) remember("rules",QFileInfo(path).absoluteFilePath());
    runFilters();
    return true;
}

void Window::autoLoadRules() {
    const auto plan = matchFileRules(readFileRules(),path_);
    if (dirty_) {
        if (!plan.paths.isEmpty())
            statusBar()->showMessage("当前规则有未保存的编辑，已跳过自动载入。",7000);
        return;
    }
    // Always start from the manual selection, never the preceding log's automatic files.
    if (plan.paths.isEmpty()) {
        if (beforeAuto_) showRules(*beforeAuto_);
        beforeAuto_.reset();
        return;
    }
    if (!beforeAuto_) beforeAuto_ = currentRules();
    RuleBundle next = plan.merge ? *beforeAuto_ : RuleBundle{};
    QString error;
    if (!next.append(plan.paths,error)) {
        showRules(*beforeAuto_);
        beforeAuto_.reset();
        statusBar()->showMessage("自动载入失败，保留手动规则   " + error.replace('\n',"  "),10000);
        return;
    }
    showRules(next);
    statusBar()->showMessage(QString("已按文件名载入 %1 份规则文件").arg(plan.paths.size()),3500);
}

bool Window::saveRules(bool as) {
    QString path = combined_ ? QString() : tatPaths_.value(0);
    if (as || path.isEmpty()) {
        path = QFileDialog::getSaveFileName(this,"保存规则",path,"过滤规则 (*.tat)");
        if (path.isEmpty()) return false;
        if (!path.endsWith(".tat",Qt::CaseInsensitive)) path += ".tat";
    }
    FilterSet set = panel_->filters();
    set.only = only_->isChecked();
    QString error;
    if (!saveTat(path,set,error)) {
        QMessageBox::warning(this,"保存失败",error);
        return false;
    }
    tatPaths_ = {path};
    combined_ = false;
    beforeAuto_.reset();
    dirty_ = false;
    updateTitle();
    remember("rules",path);
    statusBar()->showMessage("规则已保存",2500);
    return true;
}

bool Window::confirmRules() {
    if (!dirty_) return true;
    auto result = QMessageBox::question(this,"未保存的规则","是否保存修改过的过滤规则？",
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,QMessageBox::Save);
    return result == QMessageBox::Discard || (result == QMessageBox::Save && saveRules(false));
}

void Window::runFilters() {
    filterDelay_.stop();
    filterJob_.cancel();
    cycleJob_.cancel();
    auto rules = panel_->filters().rules;
    notice_->hide();
    panel_->setCounts({});
    if (!data_ || std::none_of(rules.cbegin(),rules.cend(),[](const Rule &r){return r.enabled;})) {
        filtered_.reset();
        applied_.clear();
        displayFiltered();
        return;
    }
    filterJob_.run(this,[doc=data_,rules,marks=markers_](const auto &stop){
        return std::make_shared<SearchResult>(evaluate(*doc,rules,marks,stop));
    },[this,rules](auto hits){
        if (hits->error.isEmpty()) {
            filtered_ = hits;
            applied_ = rules;
            panel_->setCounts(hits->counts);
        } else {
            notice_->setText(hits->error);
            notice_->show();
            filtered_.reset();
            applied_.clear();
        }
        displayFiltered();
    });
    updateStatus();
}

void Window::displayFiltered() {
    main_->setFilter(filtered_,applied_,only_->isChecked());
    if (context_) {
        context_->setFilter(filtered_,applied_,false);
        if (main_->current() >= 0) context_->go(main_->current());
    }
    updatePreview();
    if (!filterJob_.stop) finishNavigation();
    updateStatus();
}

Rule Window::query() const {
    Rule r;
    r.text=find_->text();
    r.sensitive=case_->isChecked();
    r.regex=syntax_->currentIndex()!=0;
    if (r.regex) r.syntax=syntax_->currentData().toString();
    return r;
}

void Window::invalidateFind() {
    debounce_.stop();
    findJob_.cancel();
    found_.reset();
    for (auto *v : {main_,context_}) v->setFind({},{});
    findInfo_->clear();
    find_->setToolTip("");
    find_->setProperty("invalid",false);
    find_->style()->polish(find_);
    if (data_ && !find_->text().isEmpty()) debounce_.start(210);
}
void Window::search(bool back, bool automatic) {
    if (!data_ || find_->text().isEmpty()) { find_->setFocus(); return; }
    debounce_.stop();
    if (found_) { navigateFind(back,automatic); return; }
    findInfo_->setText("查找中");
    auto q = query();
    findJob_.run(this,[doc=data_,q](const auto &stop){
        return std::make_shared<SearchResult>(scan(*doc,{q},{},stop));
    },[this,q,back,automatic](auto hits){
        if (!hits->error.isEmpty()) {
            findInfo_->setText("表达式错误");
            find_->setToolTip(hits->error);
            find_->setProperty("invalid",true);
            find_->style()->polish(find_);
            return;
        }
        found_ = hits;
        findInfo_->setText(number(hits->rows.size())+" 行");
        findInfo_->setToolTip(QString("全文搜索 %1 ms").arg(hits->elapsedMs));
        for (auto *v : {main_,context_}) v->setFind(hits,q);
        navigateFind(back,automatic);
    });
}

void Window::navigateFind(bool back, bool automatic) {
    // Full-text search always visits original rows. Never walk a large result
    // set on the UI thread looking for a row that also passed the filters.
    const auto &rows = found_->rows;
    if (rows.empty()) return;
    int current = active_->current();
    auto it = std::lower_bound(rows.begin(),rows.end(),current);
    if (back) {
        if (it == rows.begin()) it = rows.end();
        --it;
    } else {
        if (!automatic && it != rows.end() && *it == current) ++it;
        if (it == rows.end()) it = rows.begin();
    }
    if (active_->indexOf(*it) < 0) {
        if (automatic) {
            findInfo_->setText(number(rows.size())+" 行在原文");
            return;
        }
        only_->setChecked(false);
    }
    findInfo_->setText(number(rows.size())+" 行");
    if (main_->isHidden()) {
        split_->setChecked(true);
        find_->setFocus();
    }
    active_->go(*it);
}

void Window::cycleRule(int idx, bool back) {
    auto rules = panel_->filters().rules;
    if (!data_ || idx>=rules.size()) return;
    cycleJob_.run(this,[doc=data_,rules,idx,marks=markers_](const auto &stop){
        return std::make_shared<SearchResult>(evaluate(*doc,rules,marks,stop,idx));
    },[this,back](auto result){
        updateStatus();
        if (!result->error.isEmpty()) statusBar()->showMessage(result->error,4000);
        else active_->cycle(result->rows,back);
    });
}

void Window::changeMark(int n) {
    int bit = 1 << (n-1);
    active_->forSelection([&](int row){
        quint8 next = markers_.value(row) ^ bit;
        if (next) markers_[row] = next; else markers_.remove(row);
    });
    for (auto *v : {main_,context_}) v->setMarks(markers_);
    for (const auto &r : panel_->filters().rules)
        if (r.marker == n && r.enabled) {runFilters(); break;}
}
void Window::nextMark(int n, bool back) {
    std::vector<int> rows;
    for (auto it=markers_.cbegin(); it!=markers_.cend(); ++it)
        if (it.value() & (1<<(n-1))) rows.push_back(it.key());
    std::sort(rows.begin(),rows.end());
    active_->cycle(rows,back);
}
void Window::chooseFont() {
    bool ok = false;
    auto f = QFontDialog::getFont(&ok,panel_->logFont(),this,"默认日志字体");
    if (!ok) return;
    QSettings().setValue("logFont",f);
    panel_->setLogFont(f);
    for(auto *v : {main_,context_}) v->setTextFont(f);
    updateStatus();
}
void Window::zoom(int steps) {
    const auto &font = panel_->logFont();
    const auto size = std::clamp(main_->textFont().pointSizeF()+steps,6.0,100.0);
    for(auto *v : {main_,context_}) v->setTextFont(font,size-font.pointSizeF());
    updateStatus();
}
void Window::jump() {
    if (!data_ || !data_->size()) return;
    bool ok;
    int row = QInputDialog::getInt(this,"转到行","原始行号",std::max(1,active_->current()+1),
                                  1,data_->size(),1,&ok)-1;
    if (ok) {
        if (active_->indexOf(row)<0) only_->setChecked(false);
        if (main_->isHidden()) split_->setChecked(true);
        active_->go(row);
        active_->setFocus();
    }
}
void Window::exportLines() {
    if (!data_ || exportJob_.stop) return;
    auto path = QFileDialog::getSaveFileName(this,"导出当前视图 (UTF-8)",{},"文本 (*.txt);;日志 (*.log)");
    if (path.isEmpty()) return;
    if ((!path_.isEmpty() && QFileInfo(path) == QFileInfo(path_)) ||
        (!archivePath_.isEmpty() && QFileInfo(path) == QFileInfo(archivePath_)) ||
        currentRules().contains(path)) {
        QMessageBox::warning(this,"导出","请选择与源文件不同的文件名。");
        return;
    }
    auto hits = active_ == main_ && main_->filtered() ? filtered_ : nullptr;
    exportJob_.run(this,[path,doc=data_,hits](const auto &stop)->QString {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly)) return file.errorString();
        int count = hits ? int(hits->rows.size()) : doc->size();
        for (int i=0; i<count; ++i) {
            if (stop) return {};
            auto bytes = doc->line(hits ? hits->rows[i] : i);
            if (file.write(bytes.data(),bytes.size())!=bytes.size() || !file.putChar('\n')) return file.errorString();
        }
        if (!file.commit()) return file.errorString();
        return {};
    },[this](const QString &error) {
        if (!error.isEmpty()) QMessageBox::warning(this,"导出失败",error);
        else statusBar()->showMessage("导出完成",3000);
        updateStatus();
    });
    updateStatus();
}
void Window::dragEnterEvent(QDragEnterEvent *e) {
    if (e->possibleActions().testFlag(Qt::CopyAction) &&
        (e->mimeData()->hasUrls() || e->mimeData()->hasText() ||
         e->mimeData()->hasFormat("application/x-qt-windows-mime;value=\"Shell IDList Array\""))) {
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
}
void Window::dropEvent(QDropEvent *e) {
    openMime(e->mimeData());
    e->setDropAction(Qt::CopyAction);
    e->accept();
}
void Window::openMime(const QMimeData *mime) {
    if (!mime) return;
    const auto entry = copiedArchiveLog(mime);
    if (!entry.isEmpty()) {
        openFile(entry);
        return;
    }
    QStringList paths;
    for (const auto &url : mime->urls())
        if (url.isLocalFile()) paths << url.toLocalFile();
    if (!paths.isEmpty()) openDocuments(paths);
    else openText(mime->text());
}
void Window::openDocuments(const QStringList &paths) {
    QStringList rules;
    QString log;
    for (const auto &path : paths) {
        if (path.endsWith(".tat",Qt::CaseInsensitive)) rules << path;
        else log = path;
    }
    if (!rules.isEmpty()) {
        const bool first = tatPaths_.isEmpty() && panel_->filters().rules.isEmpty() && !dirty_;
        if (!(first && rules.size()==1 ? loadRules({rules}) : promptRules(rules))) return;
    }
    if (!log.isEmpty()) openFile(log,rules.isEmpty());
}
void Window::closeEvent(QCloseEvent *e) {
    if ((exportJob_.stop && QMessageBox::question(this,"正在导出","中止导出并关闭？")!=QMessageBox::Yes)
        || !confirmRules()) { e->ignore(); return; }
    QSettings settings;
    settings.setValue("geometry",saveGeometry());
    settings.setValue("panes",vertical_->saveState());
    e->accept();
}

DocumentEvents::DocumentEvents() {
    qApp->installEventFilter(this);
}

void DocumentEvents::attach(Window *window) {
    window_ = window;
    if (!pending_.isEmpty()) deliver(pending_);
    pending_.clear();
}

bool DocumentEvents::eventFilter(QObject *target, QEvent *event) {
    if (target != qApp || event->type() != QEvent::FileOpen) return false;
    const auto *request = static_cast<QFileOpenEvent *>(event);
    const auto path = request->file();
    if (path.isEmpty() || !request->url().isLocalFile()) return false;
    if (window_) deliver({path});
    else pending_.append(path);
    event->accept();
    return true;
}

void DocumentEvents::deliver(const QStringList &paths) {
    if (window_->isMinimized()) window_->showNormal();
    window_->openDocuments(paths);
    window_->raise();
    window_->activateWindow();
}
