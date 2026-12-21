#include "window.h"
#include "archivelogs.h"

#include <QtTest>
#include <archive.h>
#include <archive_entry.h>
#include <memory>
#include <zip.h>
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
#include <QContextMenuEvent>
#include <QMenu>
#include <QPushButton>
#include <QListWidget>
#include <QScopeGuard>
#include <QScrollBar>
#include <QTextEdit>
#include <QTextTable>
#include <QDesktopServices>
#include <QMessageBox>

namespace {
void writeArchive(const QString &path, const QString &member, const QByteArray &content,
                  const QMap<QString,QByteArray> &additional = {}) {
    std::unique_ptr<archive,decltype(&archive_write_free)> out(archive_write_new(),archive_write_free);
    auto *a = out.get();
    const auto ext = QFileInfo(path).suffix().toLower();
    if (member.isEmpty()) QCOMPARE(archive_write_set_format_raw(a),ARCHIVE_OK);
    else if (ext == "7z") QCOMPARE(archive_write_set_format_7zip(a),ARCHIVE_OK);
    else QCOMPARE(archive_write_set_format_pax_restricted(a),ARCHIVE_OK);
    if (ext == "gz" || ext == "tgz") QCOMPARE(archive_write_add_filter_gzip(a),ARCHIVE_OK);
    if (ext == "bz2" || ext == "tbz" || ext == "tbz2") QCOMPARE(archive_write_add_filter_bzip2(a),ARCHIVE_OK);
    if (ext == "xz" || ext == "txz") QCOMPARE(archive_write_add_filter_xz(a),ARCHIVE_OK);
    if (ext == "zst" || ext == "tzst") QCOMPARE(archive_write_add_filter_zstd(a),ARCHIVE_OK);
    if (ext == "lz4" || ext == "tlz4") QCOMPARE(archive_write_add_filter_lz4(a),ARCHIVE_OK);
    QByteArray bytes(256*1024,Qt::Uninitialized);
    size_t used = 0;
    QCOMPARE(archive_write_open_memory(a,bytes.data(),bytes.size(),&used),ARCHIVE_OK);
    auto add = [a](const QString &name,const QByteArray &data) {
        std::unique_ptr<archive_entry,decltype(&archive_entry_free)> e(archive_entry_new(),archive_entry_free);
        archive_entry_set_pathname_utf8(e.get(),name.toUtf8().constData());
        archive_entry_set_filetype(e.get(),AE_IFREG);
        archive_entry_set_perm(e.get(),0644);
        archive_entry_set_size(e.get(),data.size());
        QCOMPARE(archive_write_header(a,e.get()),ARCHIVE_OK);
        QCOMPARE(archive_write_data(a,data.constData(),data.size()),data.size());
        QCOMPARE(archive_write_finish_entry(a),ARCHIVE_OK);
    };
    add(member.isEmpty() ? "app.log" : member,content);
    if (!member.isEmpty()) {
        for (auto it = additional.cbegin(); it != additional.cend(); ++it) add(it.key(),it.value());
        add("empty.log",{});
        add("../bad.log","skip");
    }
    QCOMPARE(archive_write_close(a),ARCHIVE_OK);
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes.constData(),used),qint64(used));
}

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
    QList<QUrl> opened;
    int clickTop = 0;
    Q_INVOKABLE void recordUrl(QUrl url) { opened.append(url); }
    void clickLink(QTextEdit *preview, const QString &text) {
        auto cursor = preview->document()->find(text);
        QVERIFY2(!cursor.isNull(),qPrintable(text));
        cursor.setPosition(cursor.selectionStart()+1);
        preview->setTextCursor(cursor);
        preview->ensureCursorVisible();
        const auto pt = preview->cursorRect(cursor).center()+QPoint(1,0);
        QVERIFY2(!preview->anchorAt(pt).isEmpty(),qPrintable(text));
        clickTop = preview->verticalScrollBar()->value();
        QTest::mouseClick(preview->viewport(),Qt::LeftButton,{},pt);
    }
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

    void archiveLogs_data() {
        QTest::addColumn<QString>("extension");
        for (auto ext : {"ZIP","7z","tar","tar.gz","TGZ","tar.bz2","tbz","tbz2","tar.xz","txz",
                         "tar.zst","tzst","tar.lz4","tlz4"})
            QTest::newRow(ext) << QString(ext);
    }

    void archiveLogs() {
        QFETCH(QString,extension);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath("日志 1."+extension);
        const QString entry = extension == "ZIP" ? "analysis/记录 2.txt" : "analysis/log 2.txt";
        QVERIFY(isArchivePath(path));
        const auto write = [&](const QByteArray &content) {
            if (extension != "ZIP") return writeArchive(path,entry,content);
            auto *zip = zip_open(path.toUtf8().constData(), ZIP_CREATE | ZIP_TRUNCATE, nullptr);
            QVERIFY(zip);
            QVERIFY(zip_dir_add(zip,"analysis/",0)>=0);
            auto *source = zip_source_buffer(zip,content.constData(),content.size(),0);
            QVERIFY(source);
            QVERIFY(zip_file_add(zip,entry.toUtf8().constData(),source,ZIP_FL_ENC_UTF_8)>=0);
            QVERIFY(zip_file_add(zip,"empty.log",zip_source_buffer(zip,"",0,0),0)>=0);
            QVERIFY(zip_close(zip)==0);
        };
        write("one\ntwo\nthree\n");
        auto list = readArchiveLog(path,{},false);
        QVERIFY2(list.error.isEmpty(),qPrintable(list.error));
        QCOMPARE(list.entries.size(),2);
        QVERIFY(list.entries.contains(entry) && list.entries.contains("empty.log"));
        QCOMPARE(containingArchive(path+"/"+entry),path);
        QVERIFY(!readArchiveLog(path,"../bad.log",false).error.isEmpty());
        QVERIFY(!readArchiveLog(path,"nested.zip",false).error.isEmpty());
        QVERIFY(readArchiveLog(path,"empty.log",false).error.isEmpty());
        QVERIFY(!readArchiveLog(path,"missing.log",false).error.isEmpty());
        QVERIFY(readArchiveLog(path,entry,true).bytes.isEmpty());
        Window w;
        w.show();
        auto *view = w.findChild<LogView *>("mainLog");
        QTimer poll;
        bool picked = false;
        connect(&poll,&QTimer::timeout,&w,[&] {
            auto *picker = w.findChild<QDialog *>("archivePicker");
            if (!picker || !picker->isVisible()) return;
            poll.stop();
            QTimer::singleShot(1500,picker,&QDialog::reject);
            auto *search = picker->findChild<QLineEdit *>();
            auto *files = picker->findChild<QListView *>();
            QVERIFY(search && files);
            search->setText("absent");
            QCOMPARE(files->model()->rowCount(),0);
            search->setText("2.TXT");
            QCOMPARE(files->model()->rowCount(),1);
            QCOMPARE(files->currentIndex().data().toString(),entry);
            picked = true;
            QTest::keyClick(search,Qt::Key_Return);
        });
        poll.start(15);
        w.openFile(path);
        QTRY_COMPARE(view->rowCount(),3);
        QVERIFY(picked && w.windowTitle().contains(QFileInfo(entry).fileName()));
        QCOMPARE(QSettings().value("logs").toStringList().first(),path+"/"+entry);
        write("new\ntext\n");
        QCOMPARE(readArchiveLog(path,entry,false).bytes,QByteArray("new\ntext\n"));
        // Offscreen platforms need explicit activation after the modal closes.
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::keyClick(view,Qt::Key_F5);
        QTRY_COMPARE(view->rowCount(),2);
        QFile damaged(path);
        QVERIFY(damaged.open(QIODevice::WriteOnly | QIODevice::Truncate));
        damaged.write("broken");
        damaged.close();
        QVERIFY(!readArchiveLog(path,{},false).error.isEmpty());
        w.openFile(path);
        QTRY_VERIFY(w.findChild<QLabel *>("alert")->isVisible());
        QCOMPARE(view->rowCount(),2);
    }

    void standaloneLogs_data() {
        QTest::addColumn<QString>("ext");
        for (auto ext : {"gz","bz2","xz","zst","lz4"}) QTest::newRow(ext) << QString(ext);
    }

    void standaloneLogs() {
        QFETCH(QString,ext);
        QTemporaryDir dir;
        const auto path = dir.filePath("app.log."+ext);
        const auto text = QByteArray("test line\n").repeated(30000);
        writeArchive(path,{},text);
        auto result = readArchiveLog(path,{},false);
        QVERIFY2(result.error.isEmpty(),qPrintable(result.error));
        QVERIFY(result.entries.isEmpty());
        QCOMPARE(result.bytes,text);
        Window w;
        w.openFile(path);
        QTRY_COMPARE(w.findChild<LogView *>("mainLog")->rowCount(),30000);
        // Don't silently show an invalid tarball as a text stream.
        const auto renamed = dir.filePath("broken.tar."+ext);
        QVERIFY(QFile::rename(path,renamed));
        QVERIFY(!readArchiveLog(renamed,{},false).error.isEmpty());
    }

    // Optional cross-check against independent encoders and RAR fixtures.
    // samples.tsv has three fields per row: archive, member (empty for raw), expected file.
    void archiveSamples_data() {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("member");
        QTest::addColumn<QString>("expected");
        QDir folder(qEnvironmentVariable("TAT_TEST_ARCHIVE_DIR"));
        if (qEnvironmentVariableIsEmpty("TAT_TEST_ARCHIVE_DIR")) QSKIP("No local archive samples");
        QFile samples(folder.filePath("samples.tsv"));
        QVERIFY(samples.open(QIODevice::ReadOnly | QIODevice::Text));
        while (!samples.atEnd()) {
            auto fields = QString::fromUtf8(samples.readLine()).trimmed().split('\t');
            QCOMPARE(fields.size(),3);
            QTest::newRow(qPrintable(fields[0])) << folder.filePath(fields[0])
                                                << fields[1] << folder.filePath(fields[2]);
        }
    }

    void archiveSamples() {
        QFETCH(QString,file);
        QFETCH(QString,member);
        QFETCH(QString,expected);
        auto contents = readArchiveLog(file,{},false);
        QVERIFY2(contents.error.isEmpty(),qPrintable(contents.error));
        if (!member.isEmpty()) {
            QVERIFY2(contents.entries.contains(member),qPrintable(contents.entries.join(", ")));
            QVERIFY(!contents.entries.contains("../bad.log"));
            contents = readArchiveLog(file,member,false);
        }
        QVERIFY2(contents.error.isEmpty(),qPrintable(contents.error));
        QFile reference(expected);
        QVERIFY(reference.open(QIODevice::ReadOnly));
        QCOMPARE(contents.bytes,reference.readAll());
    }

    void logContextMenu() {
        Window w;
        w.show();
        auto *v = w.findChild<LogView *>("mainLog");
        auto *right = w.findChild<LogView *>("contextLog");
        auto *find = w.findChild<QLineEdit *>("find");
        auto *syntax = w.findChild<QComboBox *>("syntax");
        w.openRules(QFINDTESTDATA("examples/thread.tat"));
        w.openFile(QFINDTESTDATA("examples/thread.txt"));
        QTRY_COMPARE(v->rowCount(),2);
        auto *row = v->viewport()->findChild<QLabel *>("logRow");
        QVERIFY(row);
        int h = row->height();
        auto invoke = [&](LogView *view, QPoint pos, QString title, bool keyboard = false,
                          std::function<void()> onDialog = {}) {
            bool triggered = false;
            QObject scope;
            QTimer::singleShot(0,&scope,[&] {
                auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                auto actions = menu->actions();
                for (auto *sub : menu->findChildren<QMenu *>())
                    actions += sub->actions();
                for (auto *action : actions) {
                    if (action->text() == title && action->isEnabled()) {
                        triggered = true;
                        menu->close();
                        if (onDialog) QTimer::singleShot(0, &scope, onDialog);
                        action->trigger();
                        return;
                    }
                }
                menu->close();
            });
            QContextMenuEvent event(keyboard ? QContextMenuEvent::Keyboard : QContextMenuEvent::Mouse,
                                    pos,view->viewport()->mapToGlobal(pos));
            QApplication::sendEvent(view->viewport(), &event);
            return triggered;
        };
        v->selectAll();
        QVERIFY(invoke(v,{12,h+h/2},"复制原行号"));
        QCOMPARE(QApplication::clipboard()->text(), "8");
        QCOMPARE(v->selectionSize(),2);
        QVERIFY(invoke(v,{100,h/2},"复制并附原行号"));
        auto lines = QApplication::clipboard()->text().split('\n');
        QCOMPARE(lines.size(),2);
        QVERIFY(lines.first().startsWith("5\t") && lines.last().startsWith("8\t"));
        QVERIFY(!invoke(v,{100,3*h},"复制原行号"));
        QVERIFY(!invoke(v,{100,3*h},"添加包含规则…"));
        for (bool exclude : {false,true}) {
            bool opened = false;
            auto inspect = [&] {
                auto *editor = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(editor);
                QTimer::singleShot(1000,editor,&QDialog::reject);
                auto *pattern = editor->findChild<QLineEdit *>("rulePattern");
                QVERIFY(pattern);
                QCOMPARE(pattern->text(),lines.at(exclude).section('\t',1));
                for (auto *check : editor->findChildren<QCheckBox *>()) {
                    if (check->text() == "排除") {
                        QCOMPARE(check->isChecked(),exclude);
                        opened = true;
                    }
                }
                editor->reject();
            };
            QVERIFY(invoke(v,{100,exclude ? h+h/2 : h/2},
                           exclude ? "添加排除规则…" : "添加包含规则…",false,inspect));
            QVERIFY(opened);
        }
        QVERIFY(invoke(v,{24,h/2},"切换标记 4"));
        QCOMPARE(v->selectionSize(),2);
        QTest::keyClick(v,Qt::Key_4);
        QCOMPARE(v->current(),7);
        QTest::keyClick(v,Qt::Key_4);
        QCOMPARE(v->current(),4);
        syntax->setCurrentIndex(1);
        QVERIFY(invoke(v,{100,h+h/2},"查找此行内容"));
        QCOMPARE(syntax->currentIndex(),0);
        QCOMPARE(find->text(),lines.last().section('\t',1));
        find->clear();
        QVERIFY(invoke(v,{20,h/2},"原文对照"));
        QVERIFY(right->isVisible());
        QVERIFY(invoke(right,{100,h+h/2},"复制原行号"));
        QCOMPARE(QApplication::clipboard()->text(),"2");
        QVERIFY(invoke(right,{},"复制原行号",true));
        QCOMPARE(QApplication::clipboard()->text(),"2");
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

    void wrapRows() {
        auto clean = qScopeGuard([]{QSettings().remove("wordWrap");});
        Window w;
        w.show();
        auto *view = w.findChild<LogView *>("mainLog");
        auto *wrap = w.findChild<QToolButton *>("wordWrap");
        auto *split = w.findChild<QToolButton *>("split");
        QVERIFY(wrap && !wrap->isChecked());
        const auto raw = QString("版本升级\t").repeated(12) + QString(260,'A') + " END";
        w.openText("\033[31m"+raw+"\033[0m\nsecond\nthird\n");
        QTRY_COMPARE(view->rowCount(),3);
        QTRY_VERIFY(view->horizontalScrollBar()->maximum()>0);
        auto *first = view->findChild<QLabel *>("logRow");
        QVERIFY(first);
        int line = first->height();
        wrap->click();
        QTRY_COMPARE(view->horizontalScrollBar()->maximum(),0);
        QTRY_VERIFY(first->height()>=line*2);
        QCOMPARE(view->rowCount(),3);
        QVERIFY(redTextSize(view).height()>line);
        QTest::mouseClick(view->viewport(),Qt::LeftButton,{},QPoint(108,line+3));
        QCOMPARE(view->current(),0);
        view->copy(true);
        QCOMPARE(QApplication::clipboard()->text(),"1\t"+raw);
        QTest::mouseClick(view->viewport(),Qt::LeftButton,{},QPoint(108,first->height()+3));
        QCOMPARE(view->current(),1);
        auto height = first->height();
        split->click();
        QTRY_VERIFY(first->height()>height);
        auto *right = w.findChild<LogView *>("contextLog");
        QCOMPARE(right->horizontalScrollBar()->maximum(),0);
        Window restored;
        QVERIFY(restored.findChild<QToolButton *>("wordWrap")->isChecked());
        split->click();
        w.openText(QString(16000,'X')+"\nlast");
        QTRY_COMPARE(view->rowCount(),2);
        QTRY_VERIFY(view->verticalScrollBar()->maximum() > view->pageSize());
        QTest::keyClick(view,Qt::Key_PageDown);
        QVERIFY(view->verticalScrollBar()->value()>0);
        QCOMPARE(view->current(),0);
        QTest::keyClick(view,Qt::Key_End);
        QCOMPARE(view->current(),1);
        QCOMPARE(view->verticalScrollBar()->value(),view->verticalScrollBar()->maximum());
        QTest::keyClick(view,Qt::Key_Home);
        QCOMPARE(view->verticalScrollBar()->value(),0);
        wrap->click();
        QTRY_VERIFY(view->horizontalScrollBar()->maximum()>0);
    }

    void markdownPreview() {
        auto clean = qScopeGuard([] { QSettings().remove("markdownAuto"); });
        Window w;
        w.resize(1120,830);
        w.show();
        auto *view = w.findChild<LogView *>("mainLog");
        auto *preview = w.findChild<QTextEdit *>("markdownPreview");
        auto *md = w.findChild<QToolButton *>("markdown");
        auto *split = w.findChild<QToolButton *>("split");
        auto *automatic = w.findChild<QAction *>("markdownAuto");
        QVERIFY(preview && md && automatic && split);
        const QString raw = "# 运行记录\n\n**连接成功**，以下是本次检查结果。\n\n"
                            "- 已读取配置\n- 已加载日志\n\n"
                            "| 模块 | 状态 |\n| --- | --- |\n| 网络 | 正常 |\n\n"
                            "```text\n2026-12-21 10:02:11  READY\n```";
        w.openText(raw);
        QTRY_VERIFY(view->isVisible());
        QVERIFY(!md->isChecked());
        md->click();
        QTRY_VERIFY(preview->isVisible() && !view->isVisible());
        QCOMPARE(preview->document()->firstBlock().blockFormat().headingLevel(),1);
        QVERIFY(preview->document()->find("连接成功").charFormat().fontWeight()>=QFont::Bold);
        QVERIFY(preview->document()->find("配置").currentList());
        QVERIFY(preview->document()->find("网络").currentTable());
        QVERIFY(preview->toPlainText().contains("READY"));
        QVERIFY(!preview->toPlainText().contains("**"));
        QVERIFY(preview->isReadOnly());
        QCoreApplication::processEvents();
        const auto shot = qEnvironmentVariable("TAT_MARKDOWN_SCREENSHOT");
        if (!shot.isEmpty()) QVERIFY(w.grab().save(shot));
        auto *wrap = w.findChild<QToolButton *>("wordWrap");
        QVERIFY(preview->document()->find("READY").blockFormat().nonBreakableLines());
        wrap->click();
        QVERIFY(!preview->document()->find("READY").blockFormat().nonBreakableLines());
        wrap->click();
        split->click();
        QTRY_VERIFY(preview->isVisible() && view->isVisible());
        QVERIFY(view->width()>200 && preview->width()>200);
        view->selectAll();
        view->copy();
        QCOMPARE(QApplication::clipboard()->text(),raw);
        md->click();
        QTRY_VERIFY(w.findChild<LogView *>("contextLog")->isVisible());
        split->click();
        automatic->setChecked(true);
        QTemporaryDir dir;
        QString path = dir.filePath("docs.tgz");
        const QString member = "docs/guide.MD";
        writeArchive(path,member,raw.toUtf8());
        w.openFile(path+"/"+member);
        QTRY_VERIFY(md->isChecked() && preview->isVisible());
        QVERIFY(preview->toPlainText().contains("运行记录"));
        writeArchive(path,member,"# Updated\n\nF5");
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        QTest::keyClick(preview,Qt::Key_F5);
        QTRY_VERIFY(preview->toPlainText().contains("Updated"));
        w.openText("log\n");
        QTRY_VERIFY(!md->isChecked() && view->isVisible());
        QVERIFY(preview->toPlainText().isEmpty());
    }

    void markdownLinks() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Window w;
        w.show();
        w.activateWindow();
        const auto home = dir.filePath("start.md");
        const auto chapter = dir.filePath("中文 1.md");
        QFile file(home);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("[打开章节](中文%201.md#检查-结果)\n\n[找不到](missing.md)\n\n"
                   "[外部页面](https://example.org/docs?q=1#section)\n\n"
                   "[不应打开](custom:foo)\n\n[本页跳转](#末尾)\n\n");
        file.write(QByteArray("paragraph\n\n").repeated(60)+"## 末尾\n");
        file.close();
        file.setFileName(chapter);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray("# Chapter\n\n")+QByteArray("line\n\n").repeated(60)+"## 检查 结果\n");
        file.close();
        QDesktopServices::setUrlHandler("https",this,"recordUrl");
        QDesktopServices::setUrlHandler("custom",this,"recordUrl");
        auto clean = qScopeGuard([]{
            QDesktopServices::unsetUrlHandler("https");
            QDesktopServices::unsetUrlHandler("custom");
        });
        opened.clear();
        auto *preview = w.findChild<QTextEdit *>("markdownPreview");
        auto *back = w.findChild<QToolButton *>("markdownBack");
        w.openFile(home);
        QTRY_VERIFY(w.windowTitle().contains("start.md"));
        w.findChild<QToolButton *>("markdown")->setChecked(true);
        QTRY_VERIFY(preview->isVisible());
        clickLink(preview,"外部页面");
        QTRY_COMPARE(opened,QList<QUrl>{QUrl("https://example.org/docs?q=1#section")});
        clickLink(preview,"不应打开");
        QCOMPARE(opened.size(),1);
        clickLink(preview,"本页跳转");
        QVERIFY(preview->verticalScrollBar()->maximum()>clickTop);
        QTRY_COMPARE(preview->verticalScrollBar()->value(),preview->verticalScrollBar()->maximum());
        QVERIFY(back->isVisible());
        back->click();
        QCOMPARE(preview->verticalScrollBar()->value(),clickTop);
        QVERIFY(!back->isVisible());
        clickLink(preview,"打开章节");
        QTRY_VERIFY(w.windowTitle().contains("中文 1.md"));
        QTRY_VERIFY(preview->verticalScrollBar()->value()>0);
        QVERIFY(preview->isVisible() && back->isVisible());
        QTest::keyClick(preview,Qt::Key_Left,Qt::AltModifier);
        QTRY_VERIFY(w.windowTitle().contains("start.md"));
        QVERIFY(preview->isVisible() && !back->isVisible());
        QCOMPARE(preview->verticalScrollBar()->value(),clickTop);
        clickLink(preview,"找不到");
        QTRY_VERIFY(w.findChild<QLabel *>("alert")->isVisible());
        QVERIFY(w.windowTitle().contains("start.md") && !back->isVisible());
    }

    void archiveLinks() {
        QTemporaryDir dir;
        const auto path = dir.filePath("links.tgz");
        writeArchive(path,"docs/start.md",
                     "[章节](sub/guide.md)\n\n[越界](../../escape.md)\n\n"
                     "[图片](../plot.png)\n\n[网页](../index.html)",
                     {{"docs/sub/guide.md","[数据](../../data.csv#L2)"},
                      {"data.csv","a,b\n1,2\n"},{"plot.png","sample"},{"index.html","<p>test</p>"}});
        QDesktopServices::setUrlHandler("file",this,"recordUrl");
        auto clean = qScopeGuard([]{ QDesktopServices::unsetUrlHandler("file"); });
        opened.clear();
        Window w;
        w.show();
        auto *preview = w.findChild<QTextEdit *>("markdownPreview");
        auto *back = w.findChild<QToolButton *>("markdownBack");
        w.openFile(path+"/docs/start.md");
        QTRY_VERIFY(w.windowTitle().contains("start.md"));
        w.findChild<QToolButton *>("markdown")->setChecked(true);
        clickLink(preview,"越界");
        QVERIFY(!back->isVisible() && opened.isEmpty());
        clickLink(preview,"图片");
        QTRY_COMPARE(opened.size(),1);
        QFile temp(opened.first().toLocalFile());
        QVERIFY(temp.open(QIODevice::ReadOnly));
        QCOMPARE(temp.readAll(),QByteArray("sample"));
        temp.close();
        QTimer::singleShot(30,&w,[&w] {
            if (auto *box = w.findChild<QMessageBox *>()) box->reject();
        });
        clickLink(preview,"网页");
        QCOMPARE(opened.size(),1);
        clickLink(preview,"章节");
        QTRY_VERIFY(w.windowTitle().contains("guide.md"));
        QVERIFY(back->isVisible() && preview->isVisible());
        clickLink(preview,"数据");
        QTRY_VERIFY(w.windowTitle().contains("data.csv"));
        QVERIFY(!preview->isVisible());
        QCOMPARE(w.findChild<LogView *>("mainLog")->current(),1);
        back->click();
        QTRY_VERIFY(w.windowTitle().contains("guide.md") && preview->isVisible());
        back->click();
        QTRY_VERIFY(w.windowTitle().contains("start.md") && !back->isVisible());
    }

    void markdownPages() {
        Window w;
        w.show();
        auto *md = w.findChild<QToolButton *>("markdown");
        auto *preview = w.findChild<QTextEdit *>("markdownPreview");
        auto *range = w.findChild<QLabel *>("markdownRange");
        auto *view = w.findChild<LogView *>("mainLog");
        w.openText("# Start\n"+QString("some content\n").repeated(5000)+"\n# Final");
        QTRY_COMPARE(view->rowCount(),5003);
        md->click();
        QTRY_VERIFY(range->isVisible());
        QVERIFY(!preview->toPlainText().contains("Final"));
        auto buttons = range->parentWidget()->findChildren<QToolButton *>();
        QCOMPARE(buttons.size(),2);
        buttons[1]->click();
        QVERIFY(preview->toPlainText().contains("Final"));
        buttons[0]->click();
        QVERIFY(preview->toPlainText().contains("Start"));
        auto *find = w.findChild<QLineEdit *>("find");
        find->setText("Final");
        QTest::keyClick(find,Qt::Key_Return);
        QTRY_COMPARE(view->current(),5002);
        QVERIFY(preview->isVisible() && view->isVisible());
        QVERIFY(preview->toPlainText().contains("Final"));
        view->go(0);
        QVERIFY(preview->toPlainText().contains("Start"));
    }

    void largeScrollAndStaleJobs_data() {
        QTest::addColumn<bool>("wrap");
        QTest::newRow("single line") << false;
        QTest::newRow("wrap") << true;
    }

    void largeScrollAndStaleJobs() {
        QFETCH(bool,wrap);
        Window w;
        w.show();
        auto *view = w.findChild<LogView *>("mainLog");
        w.openText(QString("stale\n").repeated(500000));
        w.openText(QString("1234 entry\n").repeated(1000000) + "end");
        QTRY_COMPARE_WITH_TIMEOUT(view->rowCount(),1000001,10000);
        view->setWrap(wrap);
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
