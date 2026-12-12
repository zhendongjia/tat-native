#include "search.h"

#include "filters.h"
#include "logdata.h"

#include <QElapsedTimer>
#include <QRegularExpression>
#include <QThread>
#include <boost/regex/icu.hpp>
#include <unicode/uchar.h>
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <memory>
#include <thread>

#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
#include <arm_neon.h>
#endif

namespace {

char fold(char c)
{
    return c >= 'A' && c <= 'Z' ? char(c + 32) : c;
}

// Search the original snapshot. No QString conversion, allocations or case-folded
// copy of the log in the hot loop. Uncased Chinese characters match byte-for-byte.
class Literal {
public:
    bool prepare(const QString &text, bool sensitive)
    {
        needle = text.toUtf8();
        if (sensitive) return true;
        // Case-free scripts, punctuation and emoji are safe for byte matching.
        // For accented or other cased scripts, compile a Unicode literal once.
        for (auto c : text.toUcs4())
            if (c > 127 && u_hasBinaryProperty(c, UCHAR_CASED)) return false;
        for (char &c : needle) {
            c = fold(c);
            asciiFold |= c >= 'a' && c <= 'z';
            // Long s and Kelvin sign can fold to plain ASCII.
            if (c == 's' || c == 'k') special = text;
        }
        return true;
    }

    bool matches(QByteArrayView line) const
    {
        const auto n = needle.size();
        if (!n) return true;
        const char *p = line.data();
        const auto count = line.size() - n + 1;
        bool high = false;
        if (count > 0) {
            const char *end = p + count;
#if defined(__SSE2__) || defined(_M_X64)
            if (count >= 16) {
                // Compare both ends of 16 candidate positions in parallel. Read
                // the final vector with overlap, never beyond the current line.
                const auto mask = [this](char c) {
                    return _mm_set1_epi8(asciiFold && c >= 'a' && c <= 'z' ? 32 : 0);
                };
                const auto lo = _mm_set1_epi8(needle.front()), hi = _mm_set1_epi8(needle.back());
                const auto m1 = mask(needle.front()), m2 = mask(needle.back());
                __m128i all = _mm_setzero_si128();
                for (;;) {
                    const auto a = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p));
                    const auto b = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + n - 1));
                    all = _mm_or_si128(all, _mm_or_si128(a, b));
                    const auto first = _mm_cmpeq_epi8(_mm_or_si128(a, m1), lo);
                    const auto last = _mm_cmpeq_epi8(_mm_or_si128(b, m2), hi);
                    unsigned bits = _mm_movemask_epi8(_mm_and_si128(first, last));
                    while (bits) {
                        if (n <= 2 || equal(p + std::countr_zero(bits))) return true;
                        bits &= bits - 1;
                    }
                    if (p == end - 16) break;
                    p = std::min(p + 16, end - 16);
                }
                high = _mm_movemask_epi8(all) || count < n;
                p = end;
            }
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
            if (count >= 16) {
                if (!asciiFold) return neon<false>(p, end, high);
                if (neon<true>(p, end, high)) return true;
                p = end;
            }
#endif
            if (p < end) {
                if (!asciiFold) return line.contains(needle);
                high = true;
                for (; p < end; ++p)
                    if (fold(*p) == needle.front() && equal(p)) return true;
            }
        }
        if (high && !special.isEmpty() && (line.contains("\xc5\xbf") || line.contains("\xe2\x84\xaa")))
            return QString::fromUtf8(line).contains(special, Qt::CaseInsensitive);
        return false;
    }

private:
#if defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
    template<bool Fold>
    bool neon(const char *p, const char *end, bool &high) const
    {
        const auto n = needle.size();
        const auto mask = [](char c) {
            return vdupq_n_u8(Fold && c >= 'a' && c <= 'z' ? 32 : 0);
        };
        const auto lo = vdupq_n_u8(needle.front()), hi = vdupq_n_u8(needle.back());
        const auto m1 = mask(needle.front()), m2 = mask(needle.back());
        auto all = vdupq_n_u8(0);
        const auto count = end - p;
        for (;;) {
            const auto a = vld1q_u8(reinterpret_cast<const uint8_t *>(p));
            const auto b = vld1q_u8(reinterpret_cast<const uint8_t *>(p + n - 1));
            if constexpr (Fold) all = vorrq_u8(all, vorrq_u8(a, b));
            const auto first = vceqq_u8(vorrq_u8(a, m1), lo);
            const auto last = vceqq_u8(vorrq_u8(b, m2), hi);
            // Pack sixteen lane flags into four bits each, keeping a single
            // bit from each nibble to enumerate candidate positions.
            const auto pairs = vreinterpretq_u16_u8(vandq_u8(first, last));
            const auto packed = vreinterpret_u64_u8(vshrn_n_u16(pairs, 4));
            uint64_t bits = vget_lane_u64(packed, 0) & UINT64_C(0x1111111111111111);
            while (bits) {
                const char *start = p + std::countr_zero(bits) / 4;
                if (n <= 2 || (Fold ? equal(start) : std::memcmp(start, needle.constData(), n) == 0))
                    return true;
                bits &= bits - 1;
            }
            if (p == end - 16) break;
            p = std::min(p + 16, end - 16);
        }
        if constexpr (Fold) high = vmaxvq_u8(all) >= 128 || count < n;
        return false;
    }
#endif

    bool equal(const char *p) const
    {
        if (!asciiFold) return std::memcmp(p, needle.constData(), needle.size()) == 0;
        for (char c : needle)
            if (fold(*p++) != c) return false;
        return true;
    }

    QByteArray needle;
    QString special;
    bool asciiFold = false;
};

QString pcreError(int code)
{
    PCRE2_UCHAR buffer[256] = {};
    pcre2_get_error_message(code, buffer, sizeof(buffer));
    return QString::fromUtf8(reinterpret_cast<const char *>(buffer));
}

boost::u32regex posixRegex(const Rule &rule)
{
    auto syntax = rule.syntax == "extended" ? boost::regex_constants::extended
                                          : boost::regex_constants::basic;
    auto flags = syntax & ~boost::regex_constants::collate;
    if (!rule.sensitive) flags |= boost::regex_constants::icase;
    const auto bytes = rule.text.toUtf8();
    return boost::make_u32regex(bytes.cbegin(), bytes.cend(), flags);
}

struct Pattern {
    int index = 0;
    bool styled = false, exclude = false;
    int mark = 0;
    Literal literal;
    std::unique_ptr<boost::u32regex> posix;
    std::unique_ptr<pcre2_code, decltype(&pcre2_code_free)> code{nullptr, pcre2_code_free};

    QString prepare(int id, const Rule &rule)
    {
        index = id;
        styled = rule.fg.isValid() || rule.bg.isValid() || rule.font.resolveMask() != 0;
        exclude = rule.excluding;
        if (rule.marker < 0 || rule.marker > 8) return QStringLiteral("无效的标记编号");
        if (rule.marker) {
            mark = 1 << (rule.marker - 1);
        } else if (!rule.regex && literal.prepare(rule.text, rule.sensitive)) {
            return {};
        } else if (!rule.regex || rule.syntax == "pcre2") {
            int err;
            PCRE2_SIZE offset;
            const QByteArray pattern = rule.text.toUtf8();
            const auto flags = PCRE2_UTF | (rule.regex ? PCRE2_UCP : PCRE2_LITERAL) |
                               (rule.sensitive ? 0 : PCRE2_CASELESS);
            code.reset(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(pattern.constData()),
                                     pattern.size(), flags, &err, &offset, nullptr));
            if (!code)
                return QStringLiteral("UTF-8 偏移 %1 · %2").arg(offset).arg(pcreError(err));
            // Unsupported JIT constructs automatically use the PCRE2 interpreter.
            pcre2_jit_compile(code.get(), PCRE2_JIT_COMPLETE);
        } else if (rule.syntax == "extended" || rule.syntax == "basic") {
            posix = std::make_unique<boost::u32regex>(posixRegex(rule));
        } else {
            return QStringLiteral("未知正则语法 %1").arg(rule.syntax);
        }
        return {};
    }

    int match(QByteArrayView line, int marks, pcre2_match_data *scratch) const
    {
        if (mark) return (marks & mark) != 0;
        if (code) {
            // LogData guarantees valid UTF-8. Revalidating each row for each
            // expression would cost another full pass per enabled rule.
            const int rc = pcre2_match(code.get(), reinterpret_cast<PCRE2_SPTR>(line.data()),
                                       line.size(), 0, PCRE2_NO_UTF_CHECK, scratch, nullptr);
            return rc >= 0 ? 1 : rc == PCRE2_ERROR_NOMATCH ? 0 : rc;
        }
        if (posix)
            return boost::u32regex_search(line.begin(), line.end(), *posix, boost::match_any);
        return literal.matches(line);
    }
};

QString ruleError(int index, const QString &error)
{
    return QStringLiteral("规则 %1 · %2").arg(index + 1).arg(error);
}

struct Part {
    std::vector<int> rows, colors;
};

struct Worker {
    std::vector<int> counts;
    QString error;
};

} // namespace

using MatchData = std::unique_ptr<pcre2_match_data, decltype(&pcre2_match_data_free)>;

struct LineMatcher::Impl {
    Pattern pattern;
    MatchData scratch{nullptr, pcre2_match_data_free};
    QString error;
    QString text;
    Qt::CaseSensitivity sensitivity = Qt::CaseSensitive;
};

LineMatcher::LineMatcher(const Rule &rule) : impl(std::make_unique<Impl>())
{
    try {
        impl->error = impl->pattern.prepare(0, rule);
        if (impl->pattern.code) {
            impl->scratch.reset(pcre2_match_data_create_from_pattern(impl->pattern.code.get(), nullptr));
            if (!impl->scratch) throw std::bad_alloc();
        }
        impl->text = rule.text;
        if (!rule.sensitive) impl->sensitivity = Qt::CaseInsensitive;
    } catch (const std::exception &e) {
        impl->error = QString::fromUtf8(e.what());
    }
}

LineMatcher::~LineMatcher() = default;

QString LineMatcher::error() const { return impl->error; }

bool LineMatcher::match(QByteArrayView line, QStringList *captures)
{
    if (captures) captures->clear();
    if (!impl->error.isEmpty()) return false;
    if (!line.data()) line = QByteArrayView("");
    const auto &p = impl->pattern;
    try {
        if (captures && p.posix) {
            boost::match_results<const char *> hits;
            if (!boost::u32regex_search(line.begin(), line.end(), hits, *p.posix, boost::match_posix))
                return false;
            for (const auto &hit : hits)
                captures->append(QString::fromUtf8(hit.first, hit.second - hit.first));
            return true;
        }
        const int hit = p.match(line, 0, impl->scratch.get());
        if (hit < 0) impl->error = pcreError(hit);
        if (hit <= 0) return false;
        if (captures && p.code) {
            const auto *o = pcre2_get_ovector_pointer(impl->scratch.get());
            const auto n = pcre2_get_ovector_count(impl->scratch.get());
            for (unsigned i = 0; i < n; ++i) {
                const auto a = o[2 * i], b = o[2 * i + 1];
                captures->append(a == PCRE2_UNSET || b < a ? QString()
                    : QString::fromUtf8(line.data() + a, qsizetype(b - a)));
            }
        } else if (captures) {
            const auto text = QString::fromUtf8(line);
            const auto at = text.indexOf(impl->text, 0, impl->sensitivity);
            captures->append(text.mid(at, impl->text.size()));
        }
        return true;
    } catch (const std::exception &e) {
        impl->error = QString::fromUtf8(e.what());
        return false;
    }
}

SearchResult scan(const LogData &data, const QList<Rule> &rules,
                  const QHash<int, quint8> &markers, const std::atomic_bool &stop)
{
    QElapsedTimer clock;
    clock.start();
    SearchResult result;
    result.counts.fill(0, rules.size());
    std::vector<Pattern> patterns;
    bool includeAll = true, needMarks = false, needPcre = false;
    for (int i = 0; i < rules.size(); ++i) {
        if (stop.load(std::memory_order_relaxed)) return {};
        if (!rules[i].enabled) continue;
        auto &p = patterns.emplace_back();
        QString error;
        try {
            error = p.prepare(i, rules[i]);
        } catch (const std::exception &e) {
            error = QString::fromUtf8(e.what());
        }
        if (!error.isEmpty()) {
            result.error = ruleError(i, error);
            return result;
        }
        if (!p.exclude) includeAll = false;
        if (p.mark) needMarks = true;
        if (p.code) needPcre = true;
    }

    if (patterns.empty() || !data.size()) return result;

    // The work queue balances uneven line lengths. Every output partition has
    // exactly one writer, then partitions are concatenated in file order.
    constexpr int batch = 8192;
    const int batches = 1 + (data.size() - 1) / batch;
    const int threads = std::min(batches, std::clamp(QThread::idealThreadCount() - 1, 1, 16));
    std::vector<Part> parts(batches);
    std::vector<Worker> workers(threads);
    std::atomic<int> next{0};
    std::atomic_bool failure{false};
    auto run = [&](int id) {
        Worker &worker = workers[id];
        int current = -1;
        try {
            worker.counts.resize(rules.size());
            MatchData scratch(needPcre ? pcre2_match_data_create(1, nullptr) : nullptr, pcre2_match_data_free);
            if (needPcre && !scratch) throw std::bad_alloc();
            for (;;) {
                int b = next.fetch_add(1, std::memory_order_relaxed);
                if (b >= batches) break;
                Part &part = parts[b];
                const int first = b * batch;
                const int end = first + std::min(batch, data.size() - first);
                for (int row = first; row < end; ++row) {
                    if (stop.load(std::memory_order_relaxed) || failure.load(std::memory_order_relaxed))
                        return;
                    const auto line = data.line(row);
                    const int marks = needMarks ? markers.value(row) : 0;
                    bool keep = includeAll, excluded = false;
                    int color = -1;
                    for (const auto &p : patterns) {
                        current = p.index;
                        const int hit = p.match(line, marks, scratch.get());
                        if (hit == 0) continue;
                        if (hit < 0) {
                            worker.error = ruleError(current, pcreError(hit));
                            failure = true;
                            return;
                        }
                        ++worker.counts[current];
                        if (p.exclude) excluded = true;
                        else {
                            keep = true;
                            if (color < 0 && p.styled) color = current;
                        }
                    }
                    if (keep && !excluded) {
                        part.rows.push_back(row);
                        part.colors.push_back(color);
                    }
                }
            }
        } catch (const std::exception &e) {
            worker.error = ruleError(current, QString::fromUtf8(e.what()));
            failure = true;
        }
    };

    std::vector<std::thread> pool;
    pool.reserve(threads - 1);
    for (int i = 1; i < threads; ++i) {
        try {
            pool.emplace_back(run, i);
        } catch (const std::system_error &) {
            break; // Remaining workers can drain the same queue.
        }
    }
    run(0);
    for (auto &thread : pool) thread.join();
    if (stop.load(std::memory_order_relaxed)) return {};
    for (const auto &worker : workers) {
        if (!worker.error.isEmpty()) {
            result.error = worker.error;
            return result;
        }
        for (int i = 0; i < int(worker.counts.size()); ++i) result.counts[i] += worker.counts[i];
    }
    size_t hits = 0;
    for (const auto &part : parts) hits += part.rows.size();
    result.rows.reserve(hits);
    result.colors.reserve(hits);
    for (const auto &part : parts) {
        if (stop.load(std::memory_order_relaxed)) return {};
        result.rows.insert(result.rows.end(), part.rows.begin(), part.rows.end());
        result.colors.insert(result.colors.end(), part.colors.begin(), part.colors.end());
    }
    result.elapsedMs = clock.elapsed();
    return result;
}

QList<QPair<int, int>> matchRanges(const QString &line, const Rule &rule)
{
    QList<QPair<int, int>> ranges;
    if (rule.marker || rule.text.isEmpty()) return ranges;
    if (!rule.regex) {
        const auto mode = rule.sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
        qsizetype at = 0;
        while ((at = line.indexOf(rule.text, at, mode)) >= 0) {
            ranges.emplaceBack(int(at), int(rule.text.size()));
            at += rule.text.size();
        }
    } else if (rule.syntax == "pcre2") {
        auto options = QRegularExpression::UseUnicodePropertiesOption |
                       (rule.sensitive ? QRegularExpression::NoPatternOption
                                       : QRegularExpression::CaseInsensitiveOption);
        thread_local QRegularExpression re;
        if (re.pattern() != rule.text || re.patternOptions() != options)
            re = QRegularExpression(rule.text, options);
        if (!re.isValid()) return {};
        auto it = re.globalMatch(line);
        while (it.hasNext()) {
            const auto m = it.next();
            if (m.capturedLength() > 0)
                ranges.emplaceBack(int(m.capturedStart()), int(m.capturedLength()));
        }
    } else {
        try {
            const auto re = posixRegex(rule);
            const auto *s = reinterpret_cast<const char16_t *>(line.utf16());
            using It = boost::u32regex_iterator<const char16_t *>;
            for (It it(s, s + line.size(), re, boost::match_posix); it != It{}; ++it) {
                const auto &m = (*it)[0];
                if (m.first != m.second) ranges.emplaceBack(int(m.first - s), int(m.second - m.first));
            }
        } catch (const std::exception &) {
            return {}; // Syntax and execution errors are reported by scan().
        }
    }
    return ranges;
}
