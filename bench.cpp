#include "bindings.h"
#include "logdata.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTextStream>
#include <QRegularExpression>
#include <algorithm>

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    const auto args = app.arguments();
    QTextStream out(stdout);
    if (args.size() < 2) {
        out << "Usage: tat-bench file.log [filters.tat|-] [literal] [encoding] [--ansi]\n";
        return 2;
    }
    QString error;
    std::atomic_bool stop{};
    QElapsedTimer timer;
    timer.start();
    auto doc = LogData::open(args[1],args.value(4,"Auto"),args.contains("--ansi"),stop,error);
    if (!doc) { out << error << Qt::endl; return 1; }
    out << "bytes=" << doc->bytes() << " lines=" << doc->size() << " encoding=" << doc->encoding()
        << " replacements=" << doc->replacements() << " open_ms=" << timer.elapsed() << Qt::endl;
    if (args.size() > 2 && args[2] != "-") {
        FilterSet f;
        if (!loadTat(args[2],f,error)) { out << error << Qt::endl; return 1; }
        auto hits = evaluate(*doc,f.rules,{},stop);
        if (!hits.error.isEmpty()) { out << hits.error << Qt::endl; return 1; }
        out << "rules=" << f.rules.size() << " filter_hits=" << hits.rows.size()
            << " filter_ms=" << hits.elapsedMs << Qt::endl;
    }
    if (args.size() > 3) {
        auto needle = args[3];
        std::vector<double> times[2];
        for (int trial=0; trial<6; ++trial) {
            std::vector<int> first;
            for (int j=0; j<2; ++j) {
                int mode = (trial+j)%2;
                Rule r;
                r.regex = mode;
                r.text = mode ? QRegularExpression::escape(needle) : needle;
                timer.restart();
                auto result = scan(*doc,{r},{},stop);
                double ms = timer.nsecsElapsed()/1e6;
                if (!result.error.isEmpty()) { out << result.error << Qt::endl; return 1; }
                if (trial) times[mode].push_back(ms);
                if (!j) first = std::move(result.rows);
                else if (result.rows != first) { out << "Different row sets\n"; return 1; }
            }
            if (!trial) out << "search_hits=" << first.size() << Qt::endl;
        }
        for (auto &v : times) std::sort(v.begin(),v.end());
        out << "median_ms literal=" << times[0][2] << " pcre2=" << times[1][2] << Qt::endl;
    }
}
