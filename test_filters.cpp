#include "filters.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QInputDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>

class FilterTest final : public QObject {
    Q_OBJECT
private slots:
    void loadEditSave()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile source(dir.filePath("input.tat"));
        QVERIFY(source.open(QIODevice::WriteOnly));
        source.write(R"xml(<?xml version="1.0"?>
            <TextAnalysisTool.NET version="2006-12-04" showOnlyFilteredLines="True" custom="v">
              <filters category="grouped">
                <filter type="matches_text" enabled="y" excluding="n" text="&lt;a&gt; " regex="n"
                  groupname="A" description="describe" case_sensitive="n" color="123456" opt="xyz"/>
                <filter type="marked" enabled="y" excluding="y" groupname="B" marker="8"/>
                <filter type="matches_text" enabled="n" excluding="n" groupname="A" text="two"
                  regex="y" foreColor="000000" bgColor="ffeeaa" case_sensitive="y"/>
              </filters>
            </TextAnalysisTool.NET>)xml");
        source.close();

        FilterSet set, reloaded;
        QString error;
        QVERIFY2(loadTat(source.fileName(), set, error), qPrintable(error));
        QVERIFY(set.only);
        QCOMPARE(set.rules.size(), 3);
        QCOMPARE(set.rules[0].text, "<a> ");
        QCOMPARE(set.rules[0].fg, QColor("#123456"));
        QCOMPARE(set.rules[1].marker, 8);
        QVERIFY(set.rules[1].excluding);
        QCOMPARE(set.rules[2].fg, QColor(Qt::black));
        QCOMPARE(set.rules[2].bg, QColor("#ffeeaa"));
        QVERIFY(set.rules[2].regex && set.rules[2].sensitive && !set.rules[2].enabled);

        const QString copy = dir.filePath("copy.tat");
        QVERIFY2(saveTat(copy, set, error), qPrintable(error));
        QVERIFY2(loadTat(copy, reloaded, error), qPrintable(error));
        QVERIFY(reloaded == set);
        auto &r = set.rules[0];
        r.text = "tid=([0-9]+)";
        r.regex = true;
        r.syntax = "extended";
        r.bind = "tid";
        r.bindOnly = r.lockFirst = true;
        r.capture = 0;
        r.font.setFamily("Consolas");
        r.font.setPointSizeF(13.5);
        r.font.setBold(true);
        r.font.setItalic(true);
        set.rules[2].syntax = "basic";
        set.rules[2].text = "$\{tid}";
        set.rules[2].font.setBold(false);
        set.rules[2].font.setItalic(false);
        set.only = false;
        QVERIFY2(saveTat(copy, set, error), qPrintable(error));
        QVERIFY2(loadTat(copy, reloaded, error), qPrintable(error));
        QVERIFY(!reloaded.only);
        const auto &out = reloaded.rules[0];
        QCOMPARE(out.attributes.value("opt"), "xyz");
        QCOMPARE(out.font.family(), r.font.family());
        QCOMPARE(out.font.pointSizeF(), r.font.pointSizeF());
        QCOMPARE(out.font.resolveMask(), r.font.resolveMask());
        QVERIFY(out.font.bold() && out.font.italic());
        QCOMPARE(out.syntax, "extended");
        QCOMPARE(out.bind, "tid");
        QCOMPARE(out.capture, 0);
        QVERIFY(out.bindOnly && out.lockFirst);
        QCOMPARE(reloaded.rules[2].syntax, "basic");
        QCOMPARE(reloaded.rules[2].text, set.rules[2].text);
        const auto normal = reloaded.rules[2].font.resolve(out.font);
        QVERIFY(!normal.bold() && !normal.italic());
        QCOMPARE(normal.pointSizeF(), 13.5);
        QCOMPARE(reloaded.filtersAttributes.value("category"), "grouped");

        // Do not leave stale native attributes on disk when a user clears overrides.
        reloaded.rules[0].font = QFont();
        reloaded.rules[0].bind.clear();
        reloaded.rules[0].fg = QColor();
        QVERIFY2(saveTat(copy, reloaded, error), qPrintable(error));
        QVERIFY2(loadTat(copy, set, error), qPrintable(error));
        QCOMPARE(set.rules[0].font.resolveMask(), 0U);
        QVERIFY(!set.rules[0].fg.isValid());
        QVERIFY(!set.rules[0].bindOnly && !set.rules[0].lockFirst);
    }

    void ruleColorPicker()
    {
        FilterPanel panel;
        Rule preset;
        preset.text = "Match";
        preset.bg = Qt::black;
        QColor fg, bg;
        QTimer::singleShot(0, &panel, [&] {
            auto *editor = panel.findChild<QDialog *>();
            QVERIFY(editor);
            QTimer::singleShot(5000, editor, &QDialog::reject);
            QPushButton *text = nullptr, *background = nullptr, *clear = nullptr;
            for (auto *button : editor->findChildren<QPushButton *>()) {
                if (button->text() == "文字颜色") text = button;
                if (button->text().startsWith("背景颜色")) background = button;
                if (button->accessibleName() == "清除背景颜色") clear = button;
            }
            QVERIFY(text && background && clear);
            auto pick = [&](QPushButton *button, bool cancel = false) {
                QColor result;
                QTimer::singleShot(0, editor, [&, cancel] {
                    auto *picker = editor->findChild<QColorDialog *>();
                    QVERIFY(picker);
                    QTimer::singleShot(2000, picker, &QDialog::reject);
                    if (cancel)
                        QCOMPARE(picker->currentColor(), QColor(Qt::black));
                    else
                        QVERIFY(picker->currentColor().value() > 0);
                    // Click the hue/saturation plane without touching brightness.
                    for (auto *part : picker->findChildren<QWidget *>()) {
                        if (!QByteArray(part->metaObject()->className()).endsWith("QColorPicker"))
                            continue;
                        QTest::mouseClick(part, Qt::LeftButton, {}, part->rect().center());
                        result = picker->currentColor();
                        break;
                    }
                    if (cancel)
                        picker->reject();
                    else
                        picker->accept();
                });
                button->click();
                return result;
            };
            fg = pick(text);
            QVERIFY(fg.isValid() && fg.saturation() > 0);
            QVERIFY(text->text().endsWith(fg.name()));
            const auto fromBlack = pick(background, true);
            QVERIFY(fromBlack.isValid() && fromBlack.saturation() > 0);
            QVERIFY(background->text().endsWith("#000000"));
            clear->click();
            QVERIFY(!clear->isEnabled());
            bg = pick(background);
            QVERIFY(bg.isValid() && bg.saturation() > 0);
            QVERIFY(clear->isEnabled());
            editor->accept();
        });
        panel.addRule(preset);
        const auto set = panel.filters();
        QCOMPARE(set.rules.size(), 1);
        QCOMPARE(set.rules.first().fg, fg);
        QCOMPARE(set.rules.first().bg, bg);
        QTemporaryDir dir;
        const QString path = dir.filePath("colors.tat");
        QString error;
        FilterSet loaded;
        QVERIFY2(saveTat(path, set, error), qPrintable(error));
        QVERIFY2(loadTat(path, loaded, error), qPrintable(error));
        QCOMPARE(loaded.rules.first().fg, fg);
        QCOMPARE(loaded.rules.first().bg, bg);
    }

    void ruleSizeModes()
    {
        FilterPanel panel;
        const QFont base("monospace", 11);
        panel.setLogFont(base);
        Rule preset;
        preset.text = "Error";
        QTimer::singleShot(0, &panel, [&] {
            auto *d = panel.findChild<QDialog *>();
            QVERIFY(d);
            QTimer::singleShot(1000, d, &QDialog::reject);
            auto *mode = d->findChild<QComboBox *>("ruleSizeMode");
            auto *size = d->findChild<QDoubleSpinBox *>("ruleSize");
            QVERIFY(mode && size);
            QCOMPARE(mode->currentText(), "相对");
            QCOMPARE(size->value(), 0.0);
            size->setValue(2.5);
            mode->setCurrentIndex(1);
            QCOMPARE(size->value(), 13.5);
            mode->setCurrentIndex(0);
            QCOMPARE(size->value(), 2.5);
            d->accept();
        });
        panel.addRule(preset);
        auto set = panel.filters();
        QCOMPARE(set.rules.size(), 1);
        QVERIFY(!set.rules[0].absoluteSize());
        QCOMPARE(set.rules[0].fontSizeDelta, 2.5);
        Rule fixed;
        fixed.text = "Warning";
        fixed.font.setPointSizeF(13.5);
        Rule smaller;
        smaller.text = "Debug";
        smaller.font.setItalic(true);
        smaller.fontSizeDelta = -1.5;
        set.rules << fixed << smaller << preset;
        QTemporaryDir dir;
        const auto path = dir.filePath("sizes.tat");
        QString error;
        FilterSet loaded;
        QVERIFY2(saveTat(path, set, error), qPrintable(error));
        QVERIFY2(loadTat(path, loaded, error), qPrintable(error));
        const auto &rules = loaded.rules;
        QCOMPARE(rules.size(), 4);
        QVERIFY(!rules[0].attributes.contains("nativeFont"));
        QVERIFY(rules[1].absoluteSize());
        QVERIFY(!rules[1].attributes.contains("nativeFontSizeDelta"));
        QVERIFY(!rules[3].attributes.contains("nativeFontSizeDelta"));
        QVERIFY(!rules[3].attributes.contains("nativeFont"));
        QFont larger = base;
        larger.setPointSize(15);
        QCOMPARE(rules[0].displayFont(larger).pointSizeF(), 17.5);
        QCOMPARE(rules[1].displayFont(larger).pointSizeF(), 13.5);
        QCOMPARE(rules[2].displayFont(larger).pointSizeF(), 13.5);
        QVERIFY(rules[2].displayFont(larger).italic());
        QCOMPARE(rules[3].displayFont(larger), larger);
        loaded.rules[0].fontSizeDelta = 0;
        QVERIFY2(saveTat(path, loaded, error), qPrintable(error));
        QVERIFY2(loadTat(path, set, error), qPrintable(error));
        QVERIFY(!set.rules[0].attributes.contains("nativeFontSizeDelta"));
    }

    void malformed()
    {
        QTemporaryDir dir;
        for (const auto &invalid : {"<filter type='unknown'/>", "<filter type='marked' marker='9'/>",
                                    "<filter type='matches_text' text='a' nativeBind='9' regex='y'/>",
                                    "<unknown/>", "<filter", "<filter type='matches_text'/>"}) {
            QFile f(dir.filePath("invalid.tat"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("<TextAnalysisTool.NET><filters>");
            f.write(invalid);
            f.write("</filters></TextAnalysisTool.NET>");
            f.close();
            FilterSet set;
            set.only = true;
            QString error;
            QVERIFY(!loadTat(f.fileName(), set, error));
            QVERIFY(set.only && !error.isEmpty());
        }
    }

    void grouped()
    {
        FilterSet set;
        Rule a, b, c;
        a.text = "one";
        b.text = "two";
        c.text = "three";
        a.group = c.group = "same";
        b.group = "other";
        c.enabled = false;
        set.rules = {a, b, c};
        FilterPanel panel;
        QSignalSpy changed(&panel, &FilterPanel::changed);
        panel.setFilters(set);
        auto *tree = panel.findChild<QTreeWidget *>("filterTree");
        QVERIFY(tree);
        QCOMPARE(tree->topLevelItemCount(), 2);
        auto *group = tree->topLevelItem(0);
        QCOMPARE(group->childCount(), 2);
        QCOMPARE(group->checkState(0), Qt::PartiallyChecked);
        QCOMPARE(panel.filters().rules[1].group, "other");
        panel.setCounts({11, 22, 33});
        QCOMPARE(group->child(0)->text(3), "11");
        QVERIFY(group->child(1)->text(3).isEmpty());
        QCOMPARE(changed.count(), 0);
        panel.toggleRule(2);
        QCOMPARE(group->checkState(0), Qt::Checked);
        QCOMPARE(changed.count(), 1);
        group->setCheckState(0, Qt::Unchecked);
        QCOMPARE(changed.count(), 2);
        QVERIFY(panel.filters().rules[1].enabled);
        QVERIFY(!panel.filters().rules[2].enabled);
        panel.disableAll();
        QCOMPARE(changed.count(), 3);
        QCOMPARE(tree->topLevelItem(1)->checkState(0), Qt::Unchecked);
        tree->setCurrentItem(group);
        QTest::keyClick(tree, Qt::Key_Space);
        QCOMPARE(changed.count(), 4);
        QVERIFY(panel.filters().rules[0].enabled && panel.filters().rules[2].enabled);
    }

    void moveRenameDelete()
    {
        FilterPanel panel;
        Rule a, b, c;
        a.text = "one";
        a.group = "A";
        b.text = "two";
        b.group = "B";
        c.text = "three";
        c.group = "A";
        FilterSet set;
        set.rules = {a, b, c};
        panel.setFilters(set);
        auto *tree = panel.findChild<QTreeWidget *>("filterTree");
        QVERIFY(tree);
        auto action = [&](const QKeySequence &key) -> QAction * {
            for (auto *a : tree->actions())
                if (a->shortcut() == key)
                    return a;
            return nullptr;
        };
        auto *down = action(Qt::ALT | Qt::Key_Down);
        auto *edit = action(Qt::Key_F2);
        auto *remove = action(Qt::Key_Delete);
        QVERIFY(down && edit && remove);
        tree->setCurrentItem(tree->topLevelItem(0)->child(0));
        down->trigger();
        QCOMPARE(panel.filters().rules.at(0).text, "three");
        QCOMPARE(panel.filters().rules.at(1).text, "two");
        QCOMPARE(panel.filters().rules.at(2).text, "one");
        tree->setCurrentItem(tree->topLevelItem(0));
        down->trigger();
        QCOMPARE(panel.filters().rules.at(0).text, "two");
        QCOMPARE(panel.filters().rules.at(1).text, "three");
        QCOMPARE(panel.filters().rules.at(2).text, "one");
        QTimer::singleShot(0, &panel, [&] {
            auto *dialog = panel.findChild<QInputDialog *>();
            if (dialog) {
                dialog->setTextValue("renamed");
                dialog->accept();
            }
        });
        edit->trigger();
        QCOMPARE(panel.filters().rules.at(1).group, "renamed");
        QCOMPARE(panel.filters().rules.at(2).group, "renamed");
        remove->trigger();
        QCOMPARE(panel.filters().rules.size(), 2);
        QCOMPARE(panel.filters().rules.at(1).text, "one");
    }

    void addBinding()
    {
        FilterPanel panel;
        Rule rule;
        rule.regex = true;
        rule.text = "(abc)";
        QTimer::singleShot(0, &panel, [&] {
            auto *dialog = panel.findChild<QDialog *>();
            if (!dialog)
                return;
            QTimer::singleShot(1000, dialog, &QDialog::reject);
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            auto *bind = dialog->findChild<QLineEdit *>("ruleBinding");
            auto *pattern = dialog->findChild<QLineEdit *>("rulePattern");
            QVERIFY(buttons && bind && pattern);
            auto *ok = buttons->button(QDialogButtonBox::Ok);
            bind->setText("1tid");
            QVERIFY(!ok->isEnabled());
            bind->setText("tid");
            QVERIFY(ok->isEnabled());
            pattern->setText("abc");
            QVERIFY(!ok->isEnabled());
            pattern->setText("(abc)");
            for (auto *box : dialog->findChildren<QCheckBox *>())
                if (box->text() == "仅赋值" || box->text() == "锁定首次命中")
                    box->setChecked(true);
            ok->click();
        });
        panel.addRule(rule);
        QCOMPARE(panel.filters().rules.size(), 1);
        const Rule saved = panel.filters().rules.first();
        QCOMPARE(saved.bind, "tid");
        QVERIFY(saved.lockFirst && saved.bindOnly);
    }

    // Optional local regression. Originals are read only, all writes are in QTemporaryDir.
    void localFiles()
    {
        const QString folder = qEnvironmentVariable("TAT_TEST_FILTER_DIR");
        if (folder.isEmpty())
            QSKIP("TAT_TEST_FILTER_DIR was not set");
        const QStringList files = QDir(folder).entryList({"*.tat"}, QDir::Files);
        QVERIFY(!files.isEmpty());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        int rules = 0;
        for (const auto &name : files) {
            const QString original = QDir(folder).filePath(name);
            const QString copy = dir.filePath(name);
            FilterSet set, reloaded;
            QString error;
            QVERIFY2(loadTat(original, set, error), qPrintable(name + " " + error));
            QVERIFY2(saveTat(copy, set, error), qPrintable(name + " " + error));
            QVERIFY2(loadTat(copy, reloaded, error), qPrintable(name + " " + error));
            QVERIFY2(set == reloaded, qPrintable(name));
            rules += set.rules.size();
            QSet<QString> groups;
            for (const auto &r : set.rules)
                groups.insert(r.group);
            qInfo() << name << set.rules.size() << "rules" << groups.size() << "groups";
        }
        qInfo() << files.size() << "files," << rules << "total rules";
    }
};

QTEST_MAIN(FilterTest)
#include "test_filters.moc"
