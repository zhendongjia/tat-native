// Render the production widgets using only the checked-in thread example.
// cmake -S promo/capture -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release
// cmake --build <build> --target tat-capture
// <build>/tat-capture <output-directory>

#include "window.h"
#include <QtWidgets>
#include <QTest>

namespace {
const QSize frameSize(1200, 720);
constexpr int scale = 2;

void require(bool ok, const char *what) {
    if (!ok) qFatal("Capture failed: %s", what);
}

void settle() {
    QTest::qWait(125);
    QApplication::processEvents();
}

void coordinates(Window &w, const char *id, QWidget *widget, QRect rect = {}) {
    if (rect.isNull()) rect = widget->rect();
    QPoint p = w.mapFromGlobal(widget->mapToGlobal(rect.topLeft()));
    qInfo().noquote() << id << QRect(p * scale, rect.size() * scale);
}

void save(Window &w, const QDir &out, QString name, QDialog *modal = nullptr) {
    settle();
    require(w.size()==frameSize && w.devicePixelRatioF()==scale, "unexpected screen geometry");
    QImage target(frameSize * scale,QImage::Format_RGB32);
    target.setDevicePixelRatio(scale);
    // Offscreen has no OS compositor. Request the live application window
    // and the separate modal window in their actual stacking order.
    QPainter paint(&target);
    w.render(&paint);
    if (modal) {
        QPoint offset = w.mapFromGlobal(modal->mapToGlobal(QPoint()));
        require(w.rect().contains(QRect(offset,modal->size())), "dialog exceeds main window");
        modal->render(&paint,offset);
    }
    paint.end();
    QImageWriter png(out.filePath(name),"png");
    png.setQuality(100);
    require(png.write(target),qPrintable(png.errorString()));
    qInfo().noquote() << name << target.size();
}
}

int main(int argc, char **argv) {
    QTemporaryDir isolation;
    require(isolation.isValid(),"could not isolate settings");
    QFile config(isolation.filePath("screen.json"));
    require(config.open(QIODevice::WriteOnly),"virtual screen");
    config.write(R"({"screens":[{"name":"TAT","x":0,"y":0,"width":2880,"height":1800,"logicalDpi":96}]})");
    config.close();
    // The QPA argument parser treats a Windows drive letter's colon as an
    // option separator. Pass a relative config path while initializing Qt.
    const QString cwd = QDir::currentPath();
    require(QDir::setCurrent(isolation.path()),"temporary directory");
    qputenv("QT_QPA_PLATFORM","offscreen:configfile=screen.json");
    qputenv("QT_SCALE_FACTOR",QByteArray::number(scale));
    qputenv("QT_FORCE_STDERR_LOGGING","1");
    QApplication app(argc,argv);
    require(QDir::setCurrent(cwd),"restore working directory");
    require(app.arguments().size()==2,"supply one output directory");
    const QDir out(app.arguments()[1]);
    require(out.mkpath("."),"could not create output directory");
    app.setOrganizationName("TatNativeCapture");
    app.setApplicationName("Sample");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,isolation.path());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,isolation.path());
    app.setStyle("Fusion");
    app.setPalette(app.style()->standardPalette());
    app.setCursorFlashTime(0);
    QFont ui(QStringList{"Segoe UI","Microsoft YaHei UI"},12);
    qInfo() << "ui" << QFontInfo(ui).family() << "log" << QFontInfo(QFont("Consolas",16)).family();
    app.setFont(ui);
    QSettings().setValue("logFont",QFont("Consolas",16));

    Window w;
    w.setFont(ui);
    w.resize(frameSize);
    w.move(80,70);
    w.show();
    const QDir sample(TAT_EXAMPLES);
    auto *view = w.findChild<LogView *>("mainLog");
    auto *context = w.findChild<LogView *>("contextLog");
    auto *only = w.findChild<QToolButton *>("only");
    auto *split = w.findChild<QToolButton *>("split");
    auto *search = w.findChild<QLineEdit *>("find");
    auto *tree = w.findChild<QTreeWidget *>("filterTree");
    auto *count = w.findChild<QLabel *>("findInfo");
    require(view && context && only && split && search && tree && count,"application controls");

    w.openRules(sample.filePath("thread.tat"));
    w.openFile(sample.filePath("thread.txt"));
    require(QTest::qWaitFor([&]{return view->rowCount()==2;},5000),"example load");
    require(only->isChecked() && view->source(0)==4 && view->source(1)==7,"expected rows 5 and 8");
    only->click();
    tree->expandAll();
    for (auto *s : w.findChildren<QSplitter *>())
        if (s->orientation()==Qt::Vertical) s->setSizes({296,252});
    search->setText("ERROR");
    require(QTest::qWaitFor([&]{return count->text()=="5 行";},5000),"five error lines");
    view->go(4);
    view->setFocus();
    require(view->rowCount()==9 && view->current()==4,"full text at row 5");
    save(w,out,"all.png");
    coordinates(w,"search",search);
    coordinates(w,"only",only);
    coordinates(w,"split",split);
    coordinates(w,"tree",tree);
    coordinates(w,"main",view);
    for (auto *row : view->findChildren<QLabel *>("logRow")) {
        if (row->isVisible()) coordinates(w,qPrintable("row-"+row->accessibleName().section(' ',0,0)),row);
    }
    auto *a = tree->topLevelItem(0)->child(0);
    const QRect rule = tree->visualItemRect(a);
    coordinates(w,"rule-A",tree->viewport(),rule);

    only->click();
    view->setFocus();
    require(view->filtered() && view->rowCount()==2 && view->current()==4,"filtered row 5");
    save(w,out,"filtered.png");

    split->click();
    QTest::keyClick(view,Qt::Key_Down);
    require(view->current()==7 && context->current()==7 && context->rowCount()==9,"line 8 in context");
    save(w,out,"compare.png");
    coordinates(w,"split-left",view);
    coordinates(w,"split-right",context);

    const QPoint click(rule.left()+90,rule.center().y());
    QTest::mouseClick(tree->viewport(),Qt::LeftButton,{},click);
    bool captured=false;
    QTimer::singleShot(100,&w,[&] {
        auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
        require(dialog,"rule editor");
        auto *bind = dialog->findChild<QLineEdit *>("ruleBinding");
        auto *pattern = dialog->findChild<QLineEdit *>("rulePattern");
        require(bind && pattern && bind->text()=="tid" && pattern->text()==R"(START tid=(\d+))","thread capture fields");
        dialog->move(w.mapToGlobal(w.rect().center()-dialog->rect().center()));
        bind->setFocus();
        bind->deselect();
        pattern->deselect();
        save(w,out,"edit.png",dialog);
        coordinates(w,"editor",dialog);
        coordinates(w,"pattern",pattern);
        coordinates(w,"binding",bind);
        captured=true;
        dialog->reject();
    });
    QTest::mouseDClick(tree->viewport(),Qt::LeftButton,{},click);
    require(captured,"double-click did not open the rule editor");
    return 0;
}
