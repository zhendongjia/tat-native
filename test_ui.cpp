#include "window.h"

#include <QtTest>
#include <QCheckBox>
#include <QLineEdit>
#include <QComboBox>
#include <QToolButton>
#include <QLabel>
#include <QTreeWidget>
#include <QClipboard>
#include <QAccessible>
#include <QStyle>
#include <QFileOpenEvent>
#include <QWheelEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QListWidget>
#include <QScopeGuard>

namespace {
void wheel(LogView *view, int delta) {
    QPoint pos(20,10);
    QWheelEvent e(pos, view->viewport()->mapToGlobal(pos), {}, {0,delta},
                  Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(view->viewport(), &e);
}

// Measure just the painted rule text. Changes to the gutter or row alone must fail.
QSize redTextSize(LogView *view) {
    const auto image = view->viewport()->grab().toImage();
    QRect ink;
    for (int y=0; y<image.height(); ++y) {
        for (int x=0; x<image.width(); ++x) {
            auto c = image.pixel(x,y);
            if (qRed(c) > qGreen(c)+90 && qRed(c) > qBlue(c)+90)
                ink |= QRect(x,y,1,1);
        }
    }
    return ink.size();
}
}

class UiTests final : public QObject {
    Q_OBJECT
    QTemporaryDir settings;
private slots:
    void initTestCase() {
        QVERIFY(settings.isValid());
        QApplication::setStyle("Fusion");
        QApplication::setPalette(QApplication::style()->standardPalette());
        QCoreApplication::setOrganizationName("TatNativeTests");
        QCoreApplication::setApplicationName("Offscreen");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    }

    void checkAnsiDefault() {
        Window w;
        w.show();
        auto *view = w.findChild<LogView *>("mainLog");
        auto *ansi = w.findChild<QCheckBox *>("ansi");
        auto *startup = w.findChild<QAction *>("ansiDefault");
        QVERIFY(ansi->isChecked() && startup->isChecked());
        w.openText("\033[31m错误\033[0m\nsecond\n");
        QTRY_COMPARE(view->rowCount(),2);
        view->copy();
        QCOMPARE(QApplication::clipboard()->text(),QString("错误"));
        const auto picture = view->viewport()->grab().toImage();
        bool red = false;
        for (int y=0; y<picture.height() && !red; ++y) {
            for (int x=0; x<picture.width(); ++x) {
                const auto color = picture.pixelColor(x,y);
                if (color.red() > 150 && color.red() > color.green()+70 && color.red() > color.blue()+70) {
                    red=true;
                    break;
                }
            }
        }
        QVERIFY(red);
        ansi->click();
        QTRY_VERIFY(w.findChild<QLabel*>("busy")->text().isEmpty());
        view->copy();
        QCOMPARE(QApplication::clipboard()->text(),QString("\033[31m错误\033[0m"));
        QVERIFY(Window().findChild<QCheckBox *>("ansi")->isChecked());
        startup->trigger();
        QVERIFY(!Window().findChild<QCheckBox *>("ansi")->isChecked());
        startup->trigger();
    }

    void openFromDesktop() {
        DocumentEvents receive;
        QFileOpenEvent before(QFINDTESTDATA("examples/thread.txt"));
        QVERIFY(QCoreApplication::sendEvent(qApp,&before));
        Window w;
        w.show();
        receive.attach(&w);
        auto *v = w.findChild<LogView *>("mainLog");
        QTRY_COMPARE(v->rowCount(),9);
        QFileOpenEvent after(QUrl::fromLocalFile(QFINDTESTDATA("examples/thread.tat")));
        QVERIFY(QCoreApplication::sendEvent(qApp,&after));
        QTRY_COMPARE(v->rowCount(),2);
        QCOMPARE(v->source(0),4);
        QCOMPARE(v->source(1),7);
        QFile another(settings.filePath("中文 文件.log"));
        QVERIFY(another.open(QIODevice::WriteOnly));
        another.write("START tid=3\ntid=3 ERROR\ntid=4 ERROR");
        another.close();
        QFileOpenEvent next(another.fileName());
        QVERIFY(QCoreApplication::sendEvent(qApp,&next));
        QTRY_COMPARE(v->rowCount(),1);
        QCOMPARE(v->source(0),1);
    }

    void groupsAndNavigation() {
        Window w;
        w.show();
        auto *v = w.findChild<LogView *>("mainLog");
        auto *right = w.findChild<LogView *>("contextLog");
        auto *only = w.findChild<QToolButton *>("only");
        auto *search = w.findChild<QLineEdit *>("find");
        QString rules = QFINDTESTDATA("examples/thread.tat");
        QVERIFY(!rules.isEmpty());
        w.openRules(rules);
        w.openFile(QFINDTESTDATA("examples/thread.txt"));
        QTRY_COMPARE(v->rowCount(),2);
        QCOMPARE(v->source(0),4);
        QCOMPARE(v->source(1),7);
        QCOMPARE(v->current(),4);
        QTest::keyClick(v,Qt::Key_Space);
        QCOMPARE(v->current(),7);
#ifdef Q_OS_MACOS
        QTest::keyClick(v,Qt::Key_F,Qt::ControlModifier|Qt::AltModifier);
#else
        QTest::keyClick(v,Qt::Key_H,Qt::ControlModifier);
#endif
        QTRY_VERIFY(!only->isChecked());
        QCOMPARE(v->current(),7);
        QCOMPARE(v->rowCount(),9);
        QTest::keyClick(v,Qt::Key_2,Qt::ControlModifier);
        v->go(0);
        QTest::keyClick(v,Qt::Key_2);
        QCOMPARE(v->current(),7);
        w.findChild<QToolButton *>("split")->click();
        v->go(4);
        QCOMPARE(right->current(),4);
        QCOMPARE(right->rowCount(),9);
        w.findChild<QToolButton *>("split")->click();
        search->setText("ERROR");
        QTRY_COMPARE(w.findChild<QLabel *>("findInfo")->text(),QString("5 行"));
        QTest::keyClick(search,Qt::Key_Return);
        QCOMPARE(v->current(),6);
        QTest::keyClick(search,Qt::Key_F3);
        QCOMPARE(v->current(),7);
        w.findChild<QTreeWidget*>()->expandAll();
        w.resize(1180,760);
        QCoreApplication::processEvents();
        auto shot = qEnvironmentVariable("TAT_SCREENSHOT");
        if (!shot.isEmpty()) QVERIFY(w.grab().save(shot));
        only->click();
        v->selectAll();
        QCOMPARE(v->selectionSize(),2);
        v->copy(true);
        auto text = QApplication::clipboard()->text();
        QVERIFY(text.startsWith("5\t") && text.contains("\n8\t"));
        QVERIFY(!text.contains("tid=182"));
        search->setText("tid=182");
        QTRY_VERIFY(w.findChild<QLabel *>("findInfo")->text().contains("原文"));
        QTest::keyClick(search,Qt::Key_Return);
        QCOMPARE(v->current(),3);
        QVERIFY(!only->isChecked());
    }

    void zoomColorOnlyRule() {
        Window w;
        w.show();
        auto *v = w.findChild<LogView *>("mainLog");
        FilterSet set;
        set.only = true;
        Rule rule;
        rule.text = "Match";
        rule.fg = Qt::red;
        set.rules = {rule};
        QString error;
        const auto path = settings.filePath("color.tat");
        QVERIFY2(saveTat(path,set,error), qPrintable(error));
        w.openRules(path);
        w.openText("skip\nMatch February\n");
        QTRY_COMPARE(v->rowCount(),1);
        QCOMPARE(v->source(0),1);
        const auto before = redTextSize(v);
        QVERIFY(!before.isEmpty());
        for (int i=0; i<9; ++i) wheel(v,120);
        const auto after = redTextSize(v);
        qInfo() << "painted text before / after:" << before << after;
        QVERIFY(after.width() > before.width()*1.4);
        QVERIFY(after.height() > before.height()*1.3);
        for (int i=0; i<9; ++i) wheel(v,-120);
        QCOMPARE(redTextSize(v),before);
        QVERIFY(!QSettings().contains("logFont"));
    }

    void zoomRuleSizeModes() {
        Window w;
        w.show();
        auto *v = w.findChild<LogView *>("mainLog");
        auto *right = w.findChild<LogView *>("contextLog");
        auto *panel = w.findChild<FilterPanel *>();
        FilterSet set;
        set.only = true;
        Rule relative, fixed;
        relative.text = "relative";
        relative.fontSizeDelta = 2.5;
        fixed.text = "fixed";
        fixed.font.setPointSize(17);
        fixed.font.setBold(true);
        set.rules = {relative, fixed};
        QString error;
        const auto path = settings.filePath("size.tat");
        QVERIFY2(saveTat(path,set,error), qPrintable(error));
        w.openRules(path);
        w.openText("plain\nrelative\n\033[31mfixed\033[0m\n");
        QTRY_COMPARE(v->rowCount(),2);
        w.findChild<QToolButton *>("split")->click();
        const auto before = redTextSize(v);
        QVERIFY(!before.isEmpty());
        const auto pt = panel->logFont().pointSizeF();
        wheel(v,0);
        QCOMPARE(v->textFont().pointSizeF(),pt);
        for (int i=0; i<8; ++i) wheel(right,120);
        for (auto *view : {v,right}) {
            QCOMPARE(view->fontFor(0).pointSizeF(),pt+8);
            QCOMPARE(view->fontFor(1).pointSizeF(),pt+10.5);
            QCOMPARE(view->fontFor(2).pointSizeF(),25.0);
            QVERIFY(view->fontFor(2).bold());
        }
        QVERIFY(redTextSize(v).width() > before.width()*1.2);
        QCOMPARE(panel->logFont().pointSizeF(),pt);
        QCOMPARE(panel->filters().rules[0].fontSizeDelta,2.5);
        QCOMPARE(panel->filters().rules[1].font.pointSizeF(),17.0);
        for (int i=0; i<8; ++i) wheel(v,-120);
        QCOMPARE(redTextSize(v),before);
    }

    void ruleFileDialogs() {
        auto clean = qScopeGuard([] { QSettings().remove("fileRules"); });
        QVERIFY(readFileRules().isEmpty());
        const auto a = settings.filePath("one.tat"), b = settings.filePath("two.tat");
        RuleLoad picked{{a,b}};
        Window w;
        w.show();
        QTimer::singleShot(0, &w, [&] {
            auto *d = w.findChild<QDialog *>("ruleLoadDialog");
            QVERIFY(d);
            QTimer::singleShot(1000,d,&QDialog::reject);
            auto *mode = d->findChild<QComboBox *>("ruleLoadMode");
            auto *files = d->findChild<QListWidget *>("ruleFiles");
            QVERIFY(mode && files);
            QCOMPARE(mode->currentText(),"替换");
            mode->setCurrentIndex(1);
            for (auto *button : d->findChildren<QPushButton *>())
                if (button->text()=="下移") button->click();
            d->accept();
        });
        QVERIFY(chooseRuleLoad(&w,picked));
        QVERIFY(picked.merge);
        QCOMPARE(picked.paths,QStringList({b,a}));
        FileRule first{"*.log*",{{a}}};
        FileRule second{R"(^nav.*\.log(?:\.|$))",{{b},true},true,true};
        FileRule off{"*",{{a}},false};
        QVERIFY(writeFileRules({first,second,off}));
        const auto config = readFileRules();
        QCOMPARE(config.size(),3);
        const auto match = matchFileRules(config,"dir/Nav.log.pl9");
        QCOMPARE(match.paths,QStringList({a,b}));
        QVERIFY(!match.merge);
        QVERIFY(matchFileRules(config,"NAV.log/data.txt").paths.isEmpty());
        QVERIFY(matchFileRules({second},"NAV.log").merge);
        QCOMPARE(matchFileRules({second,first},"NAV.log").paths,QStringList({a}));
        QTimer::singleShot(0, &w, [&] {
            auto *d = w.findChild<QDialog *>("fileRulesDialog");
            QVERIFY(d);
            QTimer::singleShot(1000,d,&QDialog::reject);
            auto *name = d->findChild<QLineEdit *>("trialFileName");
            auto *result = d->findChild<QLabel *>("trialResult");
            auto *list = d->findChild<QTreeWidget *>("fileRules");
            QVERIFY(name && result && list);
            name->setText("Nav.log.pl9");
            QVERIFY(result->text().contains("one.tat") && result->text().contains("two.tat"));
            list->topLevelItem(0)->setCheckState(0,Qt::Unchecked);
            QVERIFY(result->text().contains("合并") && !result->text().contains("one.tat"));
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        QVERIFY(configureFileRules(&w,{}));
        QVERIFY(!readFileRules().at(0).enabled);
    }

    void loadSeveralRuleFiles() {
        auto clean = qScopeGuard([] { QSettings().remove("fileRules"); });
        const auto a = settings.filePath("capture.tat"), b = settings.filePath("use.tat");
        const auto c = settings.filePath("manual.tat");
        const auto nav = settings.filePath("NAV_normal.log.pl9");
        const auto other = settings.filePath("other.txt");
        for (auto path : {nav,other}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("start 42\nerror 13\nerror 42\nmanual\n");
        }
        Rule bind, use, manual;
        bind.regex = bind.bindOnly = true;
        bind.bind = "tid";
        bind.text = "start ([0-9]+)";
        use.regex = true;
        use.text = "error $" "{tid}";
        manual.text = "manual";
        QString error;
        FilterSet set;
        set.only = true;
        set.rules = {bind};
        QVERIFY(saveTat(a,set,error));
        set.rules = {use};
        QVERIFY(saveTat(b,set,error));
        set.rules = {manual};
        QVERIFY(saveTat(c,set,error));
        Window w;
        w.show();
        auto *v = w.findChild<LogView *>("mainLog");
        auto *panel = w.findChild<FilterPanel *>();
        QVERIFY(w.loadRules({{c}}));
        QVERIFY(w.loadRules({{a,b,a},true}));
        QCOMPARE(panel->filters().rules.size(),3);
        QVERIFY(w.windowTitle().contains("合并"));
        QVERIFY(!w.loadRules({{a,settings.filePath("missing.tat")}}));
        QCOMPARE(panel->filters().rules.size(),3);
        QVERIFY(w.loadRules({{c}}));
        QCOMPARE(panel->filters().rules.size(),1);
        QVERIFY(writeFileRules({{"Nav*.log*",{{a,b}}}}));
        w.openFile(nav);
        QTRY_COMPARE(v->current(),2);
        QCOMPARE(v->rowCount(),1);
        QCOMPARE(panel->filters().rules.size(),2);
        w.openFile(other);
        QTRY_COMPARE(v->current(),3);
        QCOMPARE(panel->filters().rules.size(),1);
        QVERIFY(writeFileRules({{"Nav*.log*",{{a,b},true}}}));
        w.openFile(nav);
        QTRY_COMPARE(v->rowCount(),2);
        QCOMPARE(v->source(0),2);
        QCOMPARE(v->source(1),3);
        QCOMPARE(panel->filters().rules.size(),3);
        w.openFile(nav);
        w.openRules(c); // an explicit selection while reading takes precedence
        QTRY_COMPARE(v->current(),3);
        QCOMPARE(panel->filters().rules.size(),1);
        panel->toggleRule(0);
        w.openFile(nav);
        QTRY_COMPARE(v->rowCount(),4);
        QCOMPARE(panel->filters().rules.size(),1);
        QVERIFY(!panel->filters().rules.at(0).enabled);
    }

    void fontAndRows() {
        QString error;
        std::atomic_bool stop{};
        auto doc = LogData::fromBytes("abc\nxyz", "Auto", true, stop,error);
        LogView view;
        view.setData(doc);
        QFont base("monospace",12);
        base.setItalic(true);
        view.setTextFont(base);
        Rule r;
        r.text="abc";
        r.font.setBold(true);
        r.font.setPointSize(17);
        auto hits = std::make_shared<SearchResult>(scan(*doc,{r},{},stop));
        view.setFilter(hits,{r},false);
        QVERIFY(view.fontFor(0).italic() && view.fontFor(0).bold());
        QCOMPARE(view.fontFor(0).pointSize(),17);
        QCOMPARE(view.fontFor(1).pointSize(),12);
        QVERIFY(!view.fontFor(1).bold());
    }

    void switchDuringRead() {
        Window w;
        w.show();
        auto *v = w.findChild<LogView *>("mainLog");
        w.openText("old");
        QTRY_COMPARE(v->rowCount(),1);
        w.openText("new\n\033[31mred\033[m\n");
        w.setAnsi(false);
        QTRY_COMPARE(v->rowCount(),2);
        v->go(1);
        v->copy();
        QCOMPARE(QApplication::clipboard()->text(),QString("\033[31mred\033[m"));
        w.setAnsi(true);
        QTRY_VERIFY(w.findChild<QLabel*>("busy")->text().isEmpty());
        QCOMPARE(v->current(),1);
        v->copy();
        QCOMPARE(QApplication::clipboard()->text(),QString("red"));
    }

    void largeScrollAndStaleJobs() {
        Window w;
        w.show();
        auto *view = w.findChild<LogView *>("mainLog");
        w.openText(QString("stale\n").repeated(500000));
        w.openText(QString("1234 entry\n").repeated(1000000) + "end");
        QTRY_COMPARE_WITH_TIMEOUT(view->rowCount(),1000001,10000);
        QTest::keyClick(view,Qt::Key_End);
        QCOMPARE(view->current(),1000000);
        auto labels = view->findChildren<QLabel*>("logRow");
        QVERIFY(labels.size() < 100);
        bool last = false;
        for (auto *l : labels) if (l->isVisible()) {
            auto *a = QAccessible::queryAccessibleInterface(l);
            QVERIFY(a);
            if (a->text(QAccessible::Name).contains("1000001  end")) last = true;
        }
        QVERIFY(last);
        QTest::keyClick(view,Qt::Key_PageUp);
        QVERIFY(view->current() < 1000000);
        auto *find = w.findChild<QLineEdit *>("find");
        find->setText("1234");
        QTest::keyClick(find,Qt::Key_Return);
        find->setText("end");
        QTest::keyClick(find,Qt::Key_Return);
        QTRY_COMPARE(w.findChild<QLabel *>("findInfo")->text(),QString("1 行"));
        QCOMPARE(view->current(),1000000);
    }
};
QTEST_MAIN(UiTests)
#include "test_ui.moc"
