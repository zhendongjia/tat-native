#include "bindings.h"
#include "filters.h"
#include "logdata.h"
#include "search.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <algorithm>
#include <cstdlib>

namespace {
#define CHECK(...) do { if (!(__VA_ARGS__)) qFatal("Failed line %d: %s", __LINE__, #__VA_ARGS__); } while (0)
const std::atomic_bool running{false};

std::shared_ptr<LogData> snapshot(QByteArray bytes)
{
    QString error;
    auto d = LogData::fromBytes(std::move(bytes), "UTF-8", false, running, error);
    CHECK(d && error.isEmpty());
    return d;
}

Rule rule(QString text, QString syntax = {})
{
    Rule r;
    r.text = text;
    r.regex = !syntax.isEmpty();
    if (r.regex) r.syntax = syntax;
    return r;
}

void filterTests()
{
    auto d = snapshot("Foo abc\nfoo\nabc\nfoobar\nBar\n\n");
    Rule text = rule("foo");
    Rule exact = rule("^foo", "pcre2");
    exact.sensitive = true;
    exact.font.setBold(true);
    Rule bg = rule("abc|foo", "pcre2");
    bg.bg = Qt::red;
    Rule skip = rule("bar");
    skip.excluding = true;
    Rule off = rule("[", "pcre2");
    off.enabled = false;
    Rule mark;
    mark.marker = 8;
    QHash<int, quint8> markers{{4, 128}, {5, 129}};
    auto result = scan(*d, {text, exact, bg, skip, off, mark}, markers, running);
    CHECK(result.error.isEmpty());
    CHECK(result.rows == std::vector<int>{0, 1, 2, 5});
    CHECK(result.colors == std::vector<int>{2, 1, 2, -1});
    CHECK(result.counts == QList<int>{3, 2, 4, 2, 0, 2});
    CHECK(scan(*d, {off}, markers, running).rows.empty());
    CHECK(scan(*d, {skip}, markers, running).rows == std::vector<int>{0, 1, 2, 5});
    CHECK(scan(*d, {rule("^$", "pcre2")}, {}, running).rows == std::vector<int>{5});
    CHECK(scan(*d, {rule("foo")}, {}, std::atomic_bool{true}).rows.empty());
    mark.marker = 9;
    CHECK(!scan(*d, {mark}, {}, running).error.isEmpty());
}

void syntaxTests()
{
    auto d = snapshot("A+\nAAA\naaa\n日志\n😄\n9\n");
    const auto rows = [&](const QString &text, const QString &syntax) {
        auto found = scan(*d, {rule(text, syntax)}, {}, running);
        CHECK(found.error.isEmpty());
        return found.rows;
    };
    CHECK(rows("^a+$", "extended") == std::vector<int>{1, 2});
    CHECK(rows("^a+$", "basic") == std::vector<int>{0});
    CHECK(rows(R"(^a\{3\}$)", "basic") == std::vector<int>{1, 2});
    CHECK(rows("^[[:digit:]]$", "extended") == std::vector<int>{5});
    CHECK(rows("(?<=日)志", "pcre2") == std::vector<int>{3});
    for (const QString syntax : {"basic", "extended", "pcre2"}) {
        CHECK(rows("^.$", syntax) == std::vector<int>{4, 5});
        CHECK(rows("^日.$", syntax) == std::vector<int>{3});
        CHECK(!scan(*d, {rule("[", syntax)}, {}, running).error.isEmpty());
        auto capture = rule(syntax == "basic" ? R"(id=\([0-9][0-9]*\))" : R"(id=([0-9]+))", syntax);
        QStringList fields;
        LineMatcher matcher(capture);
        CHECK(matcher.error().isEmpty());
        CHECK(matcher.match("日志 ID=345 abc", &fields));
        CHECK(fields == QStringList{"ID=345", "345"});
        CHECK(!matcher.match("日志 xyz", &fields) && fields.isEmpty());
        auto ranges = matchRanges(QStringLiteral("😄日志日志"), rule("日.", syntax));
        CHECK(ranges == QList<QPair<int, int>>{{2, 2}, {4, 2}});
        CHECK(matchRanges("a", rule("^", syntax)).empty());
    }
    CHECK(matchRanges("aba", rule("a|ab", "extended")) == QList<QPair<int, int>>{{0, 2}, {2, 1}});
    LineMatcher matcher(rule(R"((a)(b)?(c)?)", "pcre2"));
    QStringList fields;
    CHECK(matcher.match("abc", &fields) && fields == QStringList{"abc", "a", "b", "c"});
    CHECK(matcher.match("a", &fields) && fields == QStringList{"a", "a", "", ""});
}

void literalTests()
{
    // Punctuation separated by bit 5 must not alias when only letters fold.
    // Put false start/end candidates before the actual match in one vector.
    for (QString query : QStringList{"@", "[", "]", "^", "_", "[Aa]", "^_!", "+?*|$"}) {
        LineMatcher m(rule(query));
        CHECK(!m.match(QByteArrayView("")));
        for (auto text : QStringList{"`{|}~!!!!!`{|}~!!!!!", "[zz][bb][aA]........", "+...$+?*|$......"}) {
            CHECK(m.match(text.toUtf8()) == text.contains(query, Qt::CaseInsensitive));
        }
    }
    CHECK(LineMatcher(rule("")).match(QByteArrayView("")));
    // Offsets around SIMD tails, non-ASCII case folding, punctuation, NUL,
    // and hits that cross an internal 16-byte boundary.
    for (QString text : QStringList{"a", "K", "aB", "NaV", "NAV 中文", "[x]+", "日志",
                                    "KäsE", "KÄ+e", "Σ", "😄", "令牌：", QString::fromUtf8("n\0v", 3),
                                    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123"}) {
        Rule r = rule(text);
        for (bool sensitive : {false, true}) {
            r.sensitive = sensitive;
            LineMatcher matcher(r);
            for (int pad = 0; pad < 55; ++pad) {
                const auto mode = sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
                for (auto middle : QStringList{text, text.toLower(), text.toUpper(), "K", "ſ", "«»", "σ", ""}) {
                    auto line = QString(pad, '#') + middle + QString(2 * pad % 23, '!');
                    bool expected = line.contains(text, mode);
                    CHECK(matcher.match(line.toUtf8()) == expected);
                    CHECK(!matchRanges(line, r).isEmpty() == expected);
                }
            }
        }
    }
}

void bindingTests()
{
    auto d = snapshot("线程=17 工作\n开始 17\n线程=170 工作\n线程=17 工作\n"
                      "开始 25\n线程=17 工作\n线程=25 工作\n");
    Rule bind = rule(R"(^开始 ([0-9]+)$)", "pcre2");
    bind.bind = "tid";
    bind.bindOnly = true;
    Rule want = rule(R"(^线程=${tid} 工作$)", "pcre2");
    want.fg = Qt::blue;
    const auto run = [&](const QList<Rule> &rules, int target = -1) {
        return evaluate(*d, rules, {}, running, target);
    };
    auto result = run({bind, want});
    CHECK(result.error.isEmpty());
    CHECK(result.rows == std::vector<int>{3, 6});
    CHECK(result.counts == QList<int>{2, 2});
    CHECK(result.colors == std::vector<int>{1, 1});
    Rule offset = want;
    offset.fg = {};
    offset.fontSizeDelta = 2;
    CHECK(run({bind, offset}).colors == std::vector<int>{1, 1});
    CHECK(run({bind}).rows.empty());
    CHECK(run({bind, want}, 0).rows == std::vector<int>{1, 4});
    CHECK(run({bind, want}, 1).rows == std::vector<int>{3, 6});
    bind.lockFirst = true;
    CHECK(run({bind, want}).rows == std::vector<int>{3, 5});
    bind.lockFirst = false;
    bind.bindOnly = false;
    CHECK(run({bind, want}).rows == std::vector<int>{1, 3, 4, 6});
    bind.bindOnly = true;
    auto skipLast = rule("25");
    skipLast.excluding = true;
    CHECK(run({bind, want, skipLast}).rows == std::vector<int>{3});
    CHECK(!run({want, bind}).error.isEmpty());
    CHECK(!run({bind, bind, want}).error.isEmpty());
    Rule disabled = bind;
    disabled.enabled = false;
    CHECK(!run({disabled, want}).error.isEmpty());
    Rule inactive = want;
    inactive.enabled = false;
    CHECK(run({bind, inactive}).rows.empty());
    CHECK(run({bind, inactive}, 1).rows == std::vector<int>{3, 6});
    CHECK(run({disabled, inactive}).rows.empty());
    Rule invalid = bind;
    invalid.capture = 5;
    CHECK(!run({invalid, want}).error.isEmpty());

    // Captured data is literal even when it contains operators in the
    // downstream regex dialect. Also exercise multiple replacements on one line.
    auto meta = snapshot("开始 中.a+(b)[c]*{2}^$?\\x|\n"
                         "id=中.a+(b)[c]*{2}^$?\\x| 确定 中.a+(b)[c]*{2}^$?\\x|\n"
                         "id=中Xa+(b)[c]*{2}^$?\\x| 确定 中.a+(b)[c]*{2}^$?\\x|\n");
    for (QString syntax : {"pcre2", "basic", "extended"}) {
        Rule first = rule(syntax == "basic" ? R"(^开始 \(.*\)$)" : R"(^开始 (.*)$)", syntax);
        first.bindOnly = true;
        first.bind = "tid";
        for (bool regex : {false, true}) {
            Rule second = rule("id=${tid} 确定 ${tid}", regex ? syntax : QString());
            auto r = evaluate(*meta, {first, second}, {}, running);
            if (!r.error.isEmpty() || r.rows != std::vector<int>{1})
                qWarning() << syntax << regex << r.error << r.rows;
            CHECK(r.error.isEmpty() && r.rows == std::vector<int>{1});
        }
    }

    auto chain = snapshot("开始 17\n线程=17 标记=甲\n线程=25 标记=乙\n"
                          "记录 甲\n开始 25\n记录 甲\n线程=25 标记=乙\n记录 乙\n记录 甲\n");
    Rule key = rule("^线程=${tid} 标记=(.)$", "extended");
    key.bind = "key";
    key.bindOnly = true;
    Rule use = rule("记录 ${key}");
    auto chained = evaluate(*chain, {bind, key, use}, {}, running);
    CHECK(chained.error.isEmpty());
    CHECK(chained.rows == std::vector<int>{3, 7});
    CHECK(chained.counts == QList<int>{2, 2, 2});
    CHECK(!run({disabled, inactive}, 1).error.isEmpty());
}

void parallelTest()
{
    auto data = snapshot(QByteArray("hit\nmiss\n").repeated(100003));
    auto found = scan(*data, {rule("hit")}, {}, running);
    CHECK(found.counts == QList<int>{100003});
    CHECK(found.rows.size() == 100003 && found.colors.size() == found.rows.size());
    for (int i = 0; i < 100003; ++i) CHECK(found.rows[i] == 2 * i);
}

// Optional reproducible comparison, not a timing gate in CTest.
void benchmark()
{
    QByteArray chunk;
    for (int i = 0; i < 100; ++i) {
        chunk += "1230455 Controller::Next: task=running, frame=0221, ";
        chunk += i == 0 ? "JobCore::StartBatch 确定开始" : "Moving path 1 2 3";
        chunk += ", x=0000 y=52415, type=1, result=ok, extra=abc\n";
    }
    auto data = snapshot(chunk.repeated(20000));
    qInfo() << data->size() << "rows," << data->bytes() << "bytes, median of 7, ms";
    for (const auto &text : QStringList{"JobCore::StartBatch", "确定开始", "no_such_token"}) {
        for (bool sensitive : {false, true}) {
            std::vector<double> times[2];
            std::vector<int> hits;
            for (int i = -1; i < 7; ++i) {
                for (int idx = 0; idx < 2; ++idx) {
                    int regex = (idx + i + 1) % 2;
                    auto r = rule(text, regex ? "pcre2" : "");
                    r.sensitive = sensitive;
                    QElapsedTimer timer;
                    timer.start();
                    auto found = scan(*data, {r}, {}, running);
                    const auto ms = timer.nsecsElapsed() / 1e6;
                    if (i >= 0) times[regex].push_back(ms);
                    CHECK(found.error.isEmpty());
                    if (i == -1 && idx == 0) hits = found.rows;
                    CHECK(hits == found.rows);
                }
            }
            for (auto &samples : times) std::sort(samples.begin(), samples.end());
            qInfo() << text << (sensitive ? "case-sensitive" : "case-insensitive")
                    << hits.size() << "matches, literal" << times[0][3] << "PCRE2" << times[1][3];
        }
    }
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    filterTests();
    syntaxTests();
    literalTests();
    parallelTest();
    bindingTests();
    if (app.arguments().contains("--benchmark")) benchmark();
    qInfo() << "Search tests passed";
}
