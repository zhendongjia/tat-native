#include "bindings.h"
#include "logdata.h"

#include <QElapsedTimer>
#include <QRegularExpression>

namespace {
struct Reference {
    int start, size, slot;
};

struct Step {
    int index;
    std::vector<Reference> references;
    std::unique_ptr<LineMatcher> matcher;
    int revision = -1;
    int output = -1;
};

struct Value {
    QString text;
    int revision = 0;
};

// Values are text, never regex fragments. In BRE, escaping '+', '(', etc.
// would turn those literal characters into operators.
QString quoted(const QString &text, const Rule &rule) {
    if (!rule.regex) return text;
    if (rule.syntax == "pcre2") return QRegularExpression::escape(text);
    const QString meta = rule.syntax == "basic" ? "\\.^$[*" : "\\.^$[*+?(){}|";
    QString result;
    for (auto ch : text) {
        if (meta.contains(ch)) result += '\\';
        result += ch;
    }
    return result;
}
}

SearchResult evaluate(const LogData &data, const QList<Rule> &rules,
                      const QHash<int,quint8> &markers, const std::atomic_bool &stop, int target) {
    if (target >= rules.size()) return {};
    static const QRegularExpression variable(R"(\$\{([A-Za-z_][A-Za-z_0-9]*)\})");
    bool dynamic = false;
    for (int i = 0; i < rules.size() && (target < 0 || i <= target); ++i) {
        const auto &r = rules[i];
        if ((r.enabled || i == target) && (!r.bind.isEmpty() || (r.text.contains("$" "{") && r.text.contains(variable))))
            dynamic = true;
    }
    if (!dynamic) {
        if (target < 0) return scan(data, rules, markers, stop);
        auto one = rules[target];
        one.excluding = false;
        one.enabled = true;
        return scan(data, {one}, markers, stop);
    }

    QElapsedTimer timer;
    timer.start();
    SearchResult result;
    result.counts.fill(0, rules.size());
    auto invalid = [](int i, const QString &why) {
        SearchResult failed;
        failed.error = QStringLiteral("规则 %1 · %2").arg(i+1).arg(why);
        return failed;
    };
    std::vector<Step> steps;
    QHash<QString,int> names;
    std::vector<Value> values;
    bool includeAll = true, hasFilter = false;
    for (int i = 0; i < rules.size() && (target < 0 || i <= target); ++i) {
        const Rule &r = rules[i];
        if (!r.enabled && i != target) continue;
        auto &s = steps.emplace_back();
        s.index = i;
        if (!r.marker) {
            auto it = variable.globalMatch(r.text);
            while (it.hasNext()) {
                auto ref = it.next();
                auto name = ref.captured(1);
                if (!names.contains(name))
                    return invalid(i, QStringLiteral("请先启用定义 %1 的上游规则").arg(name));
                s.references.push_back({int(ref.capturedStart()), int(ref.capturedLength()), names[name]});
            }
            if (s.references.empty()) {
                s.matcher = std::make_unique<LineMatcher>(r);
                if (!s.matcher->error().isEmpty()) return invalid(i, s.matcher->error());
            }
            if (!r.bind.isEmpty()) {
                if (names.contains(r.bind)) return invalid(i, "变量名重复 · " + r.bind);
                if (!r.regex || r.capture < 0) return invalid(i, "请指定正则表达式和捕获组");
                s.output = int(values.size());
                names.insert(r.bind, s.output);
                values.emplace_back();
            }
        }
        if (s.output < 0 || !r.bindOnly) {
            hasFilter = true;
            if (!r.excluding) includeAll = false;
        }
    }
    int revision = 0;
    for (int row = 0; row < data.size(); ++row) {
        if (stop.load(std::memory_order_relaxed)) return {};
        bool keep = target < 0 && hasFilter && includeAll;
        bool excluded = false;
        int style = -1;
        auto line = data.line(row);
        for (auto &s : steps) {
            const auto &r = rules[s.index];
            if (!s.references.empty()) {
                int last = 0;
                for (auto ref : s.references) {
                    auto rev = values[ref.slot].revision;
                    if (!rev) { last = 0; break; }
                    last = std::max(last, rev);
                }
                if (s.revision != last) {
                    // A captured child belongs to its upstream value. Do not
                    // leak one thread's downstream ID into another thread.
                    if (s.output >= 0 && !r.lockFirst) values[s.output] = {};
                    s.revision = last;
                    if (!last) continue;
                    Rule bound = r;
                    for (auto ref = s.references.rbegin(); ref != s.references.rend(); ++ref)
                        bound.text.replace(ref->start, ref->size, quoted(values[ref->slot].text, r));
                    s.matcher = std::make_unique<LineMatcher>(bound);
                    if (!s.matcher->error().isEmpty()) return invalid(s.index, s.matcher->error());
                }
                if (!last) continue;
            }
            const bool bind = s.output >= 0 && (!r.lockFirst || !values[s.output].revision);
            QStringList captures;
            if (r.marker) {
                if (!(markers.value(row) & (1 << (r.marker-1)))) continue;
            } else if (!s.matcher->match(line, bind ? &captures : nullptr)) {
                if (!s.matcher->error().isEmpty()) return invalid(s.index, s.matcher->error());
                continue;
            }
            ++result.counts[s.index];
            if (bind) {
                if (r.capture >= captures.size())
                    return invalid(s.index, QStringLiteral("捕获组 %1 不存在").arg(r.capture));
                auto &v = values[s.output];
                auto &captured = captures.at(r.capture);
                if (!captured.isEmpty() && v.text != captured) {
                    v.text = captured;
                    v.revision = ++revision;
                }
            }
            if (target >= 0) {
                if (target == s.index) keep = true;
            } else if (s.output < 0 || !r.bindOnly) {
                if (r.excluding) excluded = true;
                else {
                    keep = true;
                    if (style < 0 && (r.font.resolveMask() || r.fg.isValid() || r.bg.isValid()))
                        style = s.index;
                }
            }
        }
        if (keep && !excluded) {
            result.rows.push_back(row);
            result.colors.push_back(style);
        }
    }
    result.elapsedMs = timer.elapsed();
    return result;
}
