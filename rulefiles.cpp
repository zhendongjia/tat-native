#include "rulefiles.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <utility>

namespace {
QRegularExpression expression(const FileRule &rule)
{
    return QRegularExpression(rule.regex ? rule.pattern :
        QRegularExpression::wildcardToRegularExpression(rule.pattern),
        QRegularExpression::CaseInsensitiveOption);
}

QString names(const QStringList &paths)
{
    QStringList files;
    for (const auto &p : paths) files << QFileInfo(p).fileName();
    return files.join("  +  ");
}

QString modeName(bool merge) { return merge ? "合并" : "替换"; }
}

QString FileRule::error() const
{
    if (pattern.trimmed().isEmpty()) return "请输入文件名匹配规则。";
    const auto re = expression(*this);
    if (!re.isValid()) return "表达式无效，" + re.errorString();
    if (load.paths.isEmpty()) return "请添加至少一个 .tat 文件。";
    return {};
}

bool FileRule::matches(const QString &fileName) const
{
    return enabled && error().isEmpty() && expression(*this).match(fileName).hasMatch();
}

QList<FileRule> readFileRules()
{
    QSettings settings;
    QList<FileRule> rules;
    const int n = settings.beginReadArray("fileRules");
    for (int i = 0; i < n; ++i) {
        settings.setArrayIndex(i);
        FileRule r;
        r.pattern = settings.value("pattern").toString();
        r.load.paths = settings.value("files").toStringList();
        r.load.merge = settings.value("merge", false).toBool();
        r.enabled = settings.value("enabled", true).toBool();
        r.regex = settings.value("regex", false).toBool();
        rules.append(r);
    }
    settings.endArray();
    return rules;
}

bool writeFileRules(const QList<FileRule> &rules)
{
    QSettings settings;
    settings.remove("fileRules");
    settings.beginWriteArray("fileRules", int(rules.size()));
    for (int i = 0; i < rules.size(); ++i) {
        const auto &r = rules[i];
        settings.setArrayIndex(i);
        settings.setValue("pattern", r.pattern);
        settings.setValue("files", r.load.paths);
        settings.setValue("merge", r.load.merge);
        settings.setValue("enabled", r.enabled);
        settings.setValue("regex", r.regex);
    }
    settings.endArray();
    settings.sync();
    return settings.status() == QSettings::NoError;
}

RuleLoad matchFileRules(const QList<FileRule> &rules, const QString &path)
{
    RuleLoad result;
    const auto name = QFileInfo(path).fileName();
    if (name.isEmpty()) return result;
    for (const auto &rule : rules) {
        if (!rule.matches(name)) continue;
        if (result.paths.isEmpty() || !rule.load.merge)
            result = rule.load;
        else
            result.paths.append(rule.load.paths);
    }
    result.paths.removeDuplicates();
    return result;
}

bool RuleBundle::contains(const QString &path) const
{
    const QFileInfo target(path);
    for (const auto &p : paths)
        if (p == path || QFileInfo(p) == target) return true;
    return false;
}

bool RuleBundle::append(const QStringList &files, QString &error)
{
    RuleBundle next = *this;
    for (const auto &path : files) {
        const auto full = QFileInfo(path).absoluteFilePath();
        if (next.contains(full)) continue;
        FilterSet added;
        if (!loadTat(full, added, error)) {
            error = QDir::toNativeSeparators(full) + "\n" + error;
            return false;
        }
        if (next.paths.isEmpty() && next.filters.rules.isEmpty()) {
            next.filters = std::move(added);
        } else {
            next.filters.rules.append(added.rules);
            next.combined = true;
        }
        next.paths << full;
    }
    *this = std::move(next);
    error.clear();
    return true;
}

namespace {
// The same ordered list and mode picker serve manual and filename-based loads.
bool editLoad(QWidget *parent, FileRule &rule, bool automatic)
{
    QDialog dialog(parent);
    dialog.setObjectName("ruleLoadDialog");
    dialog.setWindowTitle(automatic ? "按文件名载入规则" : "载入过滤规则");
    dialog.resize(620, 400);
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    QLineEdit *pattern = nullptr;
    QComboBox *syntax = nullptr;
    if (automatic) {
        pattern = new QLineEdit(rule.pattern);
        pattern->setObjectName("filePattern");
        pattern->setPlaceholderText("例如 NAV*.log*");
        syntax = new QComboBox;
        syntax->addItems({"通配符", "正则表达式"});
        syntax->setCurrentIndex(rule.regex);
        auto *row = new QHBoxLayout;
        row->addWidget(syntax);
        row->addWidget(pattern, 1);
        form->addRow("文件名", row);
    }
    auto *mode = new QComboBox;
    mode->setObjectName("ruleLoadMode");
    mode->addItems({"替换", "合并"});
    mode->setCurrentIndex(rule.load.merge);
    auto *hint = new QLabel;
    auto *row = new QHBoxLayout;
    row->addWidget(mode);
    row->addWidget(hint, 1);
    form->addRow("载入方式", row);
    auto describe = [=] {
        hint->setText(mode->currentIndex() ? "保留已有规则，将下列文件依次追加到末尾。"
                                          : "用下列文件替换已有规则，多份文件按顺序一起生效。");
    };
    describe();
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, describe);
    auto *files = new QListWidget;
    files->setObjectName("ruleFiles");
    files->setAlternatingRowColors(true);
    files->setTextElideMode(Qt::ElideLeft);
    layout->addWidget(files, 1);
    auto *bar = new QHBoxLayout;
    layout->addLayout(bar);
    auto *add = new QPushButton("添加文件…");
    auto *remove = new QPushButton("移除");
    auto *up = new QPushButton("上移");
    auto *down = new QPushButton("下移");
    for (auto *b : {add, remove, up, down}) bar->addWidget(b);
    bar->addStretch();
    auto *warning = new QLabel;
    warning->setTextFormat(Qt::PlainText);
    warning->setStyleSheet("color:#a43b20;");
    layout->addWidget(warning);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText(automatic ? "确定" : "载入");
    ok->setDefault(true);
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    layout->addWidget(buttons);
    auto update = [&] {
        const int i = files->currentRow();
        up->setEnabled(i > 0);
        down->setEnabled(i >= 0 && i+1 < files->count());
        remove->setEnabled(i >= 0);
        if (automatic) {
            rule.pattern = pattern->text().trimmed();
            rule.regex = syntax->currentIndex() == 1;
        }
        const auto message = automatic ? rule.error() : QString();
        warning->setText(message);
        warning->setVisible(!message.isEmpty());
        ok->setEnabled(!rule.load.paths.isEmpty() && message.isEmpty());
    };
    auto redraw = [&](int select) {
        QSignalBlocker block(files);
        files->clear();
        for (const auto &path : std::as_const(rule.load.paths)) {
            auto *item = new QListWidgetItem(QDir::toNativeSeparators(path), files);
            item->setToolTip(item->text());
        }
        files->setCurrentRow(qMin(select, files->count()-1));
        update();
    };
    QObject::connect(files, &QListWidget::currentRowChanged, &dialog, update);
    if (automatic) {
        QObject::connect(pattern, &QLineEdit::textChanged, &dialog, update);
        QObject::connect(syntax, &QComboBox::currentIndexChanged, &dialog, update);
    }
    QObject::connect(add, &QPushButton::clicked, &dialog, [&] {
        auto chosen = QFileDialog::getOpenFileNames(&dialog, "添加规则文件",
            rule.load.paths.value(0), "过滤规则 (*.tat);;所有文件 (*)");
        if (chosen.isEmpty()) return;
        rule.load.paths.append(chosen);
        rule.load.paths.removeDuplicates();
        redraw(int(rule.load.paths.size())-1);
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int i = files->currentRow();
        rule.load.paths.removeAt(i);
        redraw(i);
    });
    auto move = [&](int step) {
        const int i = files->currentRow();
        rule.load.paths.swapItemsAt(i, i+step);
        redraw(i+step);
    };
    QObject::connect(up, &QPushButton::clicked, &dialog, [&] { move(-1); });
    QObject::connect(down, &QPushButton::clicked, &dialog, [&] { move(1); });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    redraw(0);
    if (dialog.exec() != QDialog::Accepted) return false;
    rule.load.merge = mode->currentIndex() == 1;
    return true;
}
}

bool chooseRuleLoad(QWidget *parent, RuleLoad &load)
{
    FileRule edit;
    edit.load = load;
    if (!editLoad(parent, edit, false)) return false;
    load = edit.load;
    return true;
}

bool configureFileRules(QWidget *parent, const QString &currentLog)
{
    auto rules = readFileRules();
    QDialog dialog(parent);
    dialog.setObjectName("fileRulesDialog");
    dialog.setWindowTitle("按文件名自动载入规则");
    dialog.resize(800, 460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *help = new QLabel("只匹配文件名，不区分大小写。按从上到下的顺序执行，后面的「替换」会覆盖前面的结果。");
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *tree = new QTreeWidget;
    tree->setObjectName("fileRules");
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setHeaderLabels({"启用", "匹配方式", "文件名", "载入方式", "规则文件"});
    for (int i : {0,1,3}) tree->header()->setSectionResizeMode(i,QHeaderView::ResizeToContents);
    tree->setColumnWidth(2,210);
    layout->addWidget(tree,1);
    auto *bar = new QHBoxLayout;
    layout->addLayout(bar);
    auto *add = new QPushButton("新增…");
    auto *edit = new QPushButton("编辑…");
    auto *remove = new QPushButton("删除");
    auto *up = new QPushButton("上移");
    auto *down = new QPushButton("下移");
    for (auto *b : {add, edit, remove, up, down}) bar->addWidget(b);
    bar->addStretch();
    auto *preview = new QFormLayout;
    auto *name = new QLineEdit(QFileInfo(currentLog).fileName());
    name->setObjectName("trialFileName");
    name->setPlaceholderText("输入文件名，预览自动载入结果");
    auto *result = new QLabel;
    result->setObjectName("trialResult");
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    preview->addRow("试配文件名",name);
    preview->addRow("载入结果",result);
    layout->addLayout(preview);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(currentLog.isEmpty() ? "保存" : "保存并应用");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    layout->addWidget(buttons);
    auto selected = [=] { return tree->indexOfTopLevelItem(tree->currentItem()); };
    auto update = [&] {
        const int i = selected();
        edit->setEnabled(i >= 0);
        remove->setEnabled(i >= 0);
        up->setEnabled(i > 0);
        down->setEnabled(i >= 0 && i + 1 < rules.size());
        const auto plan = matchFileRules(rules, name->text());
        result->setText(rules.isEmpty() ? "暂无自动载入规则，点击「新增」开始配置。" :
            plan.paths.isEmpty() ? "未匹配" : modeName(plan.merge) + "    " + names(plan.paths));
        result->setToolTip(plan.paths.join('\n'));
    };
    auto redraw = [&](int select) {
        QSignalBlocker block(tree);
        tree->clear();
        for (const auto &r : std::as_const(rules)) {
            auto *item = new QTreeWidgetItem(tree, {"", r.regex ? "正则表达式" : "通配符",
                r.pattern, modeName(r.load.merge), names(r.load.paths)});
            item->setCheckState(0, r.enabled ? Qt::Checked : Qt::Unchecked);
            item->setToolTip(2,r.pattern);
            item->setToolTip(4,r.load.paths.join('\n'));
        }
        tree->setCurrentItem(tree->topLevelItem(qMin(select, tree->topLevelItemCount()-1)));
        update();
    };
    auto change = [&](int i) {
        FileRule r = i < 0 ? FileRule{} : rules.at(i);
        if (!editLoad(&dialog, r, true)) return;
        if (i < 0) {
            i = int(rules.size());
            rules.append(r);
        } else rules[i] = r;
        redraw(i);
    };
    auto move = [&](int step) {
        const int i = selected();
        rules.swapItemsAt(i,i+step);
        redraw(i+step);
    };
    QObject::connect(name,&QLineEdit::textChanged,&dialog,update);
    QObject::connect(tree,&QTreeWidget::currentItemChanged,&dialog,update);
    QObject::connect(tree,&QTreeWidget::itemChanged,&dialog,[&](QTreeWidgetItem *item) {
        rules[tree->indexOfTopLevelItem(item)].enabled = item->checkState(0) == Qt::Checked;
        update();
    });
    QObject::connect(tree,&QTreeWidget::itemDoubleClicked,&dialog,[&](QTreeWidgetItem *, int col) {
        if (col) change(selected());
    });
    QObject::connect(add,&QPushButton::clicked,&dialog,[&]{ change(-1); });
    QObject::connect(edit,&QPushButton::clicked,&dialog,[&]{ change(selected()); });
    QObject::connect(remove,&QPushButton::clicked,&dialog,[&] {
        const int i = selected();
        rules.removeAt(i);
        redraw(i);
    });
    QObject::connect(up,&QPushButton::clicked,&dialog,[&]{ move(-1); });
    QObject::connect(down,&QPushButton::clicked,&dialog,[&]{ move(1); });
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&] {
        if (writeFileRules(rules)) dialog.accept();
        else QMessageBox::warning(&dialog,"保存失败","无法写入用户配置。");
    });
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    redraw(0);
    return dialog.exec() == QDialog::Accepted;
}
