#include "window.h"

#include <QApplication>
#include <QFileInfo>
#include <QLibraryInfo>
#include <QStyle>
#include <QTranslator>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    DocumentEvents documents;
    app.setOrganizationName("techstop");
    app.setApplicationName("TatNative");
    app.setApplicationVersion("0.1.0");
    app.setStyle("Fusion");
    app.setPalette(app.style()->standardPalette());
    QTranslator translator;
    if (translator.load("qtbase_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&translator);

    Window window;
    QString log, tat;
    const auto args = app.arguments();
    for (int i=1; i<args.size(); ++i) {
        const auto &arg = args[i];
        if (arg.startsWith("/Filters:", Qt::CaseInsensitive)) tat = arg.mid(9);
        else if (arg == "--filters" && i+1<args.size()) tat = args[++i];
        else if (arg == "--ansi") window.setAnsi(true);
        else if (arg == "--no-ansi") window.setAnsi(false);
        else if (arg == "--encoding" && i+1<args.size()) window.setEncoding(args[++i]);
        else if (arg.endsWith(".tat", Qt::CaseInsensitive)) tat = arg;
        else log = arg;
    }
    window.show();
    documents.attach(&window);
    if (!tat.isEmpty()) window.openRules(QFileInfo(tat).absoluteFilePath());
    if (!log.isEmpty()) window.openFile(QFileInfo(log).absoluteFilePath());
    return app.exec();
}
