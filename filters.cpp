#include "filters.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFontDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTextDocument>
#include <QToolBar>
#include <QTreeWidget>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

QFont Rule::displayFont(const QFont &base, qreal zoom) const
{
    if (!hasFont())
        return base;
    QFont result = font.resolve(base);
    // QPainter resolves the font again against the widget. Keep inherited
    // properties explicit there, without changing the rule's stored mask.
    result.setResolveMask(font.resolveMask() | base.resolveMask());
    if (absoluteSize()) {
        if (zoom != 0 && font.pointSizeF() > 0)
            result.setPointSizeF(qMax(1.0, font.pointSizeF() + zoom));
    } else if (fontSizeDelta != 0) {
        result.setPointSizeF(qMax(1.0, base.pointSizeF() + fontSizeDelta));
    }
    return result;
}

namespace {
TatAttributes readAttributes(const QXmlStreamReader &xml)
{
    TatAttributes attrs;
    for (const auto &attr : xml.attributes())
        attrs.insert(attr.qualifiedName().toString(), attr.value().toString());
    return attrs;
}

bool flag(QXmlStreamReader &xml, const TatAttributes &attrs, const QString &key, bool fallback)
{
    if (!attrs.contains(key))
        return fallback;
    const QString s = attrs.value(key).toLower();
    if (s == "y" || s == "true" || s == "1")
        return true;
    if (s != "n" && s != "false" && s != "0")
        xml.raiseError("无效的开关属性 " + key);
    return false;
}

QColor parseColor(QXmlStreamReader &xml, QString value)
{
    if (value.isEmpty())
        return {};
    if (value.startsWith('#'))
        value.remove(0, 1);
    QColor color("#" + value);
    if (!color.isValid() || value.size() != 6)
        xml.raiseError("颜色应为六位 RGB 十六进制值");
    return color;
}

bool validBinding(const QString &name)
{
    static const QRegularExpression identifier("^[a-zA-Z_][a-zA-Z0-9_]*$");
    return identifier.match(name).hasMatch();
}

Rule readRule(QXmlStreamReader &xml)
{
    Rule rule;
    rule.attributes = readAttributes(xml);
    const auto &a = rule.attributes;
    rule.enabled = flag(xml, a, "enabled", true);
    rule.excluding = flag(xml, a, "excluding", false);
    rule.group = a.value("groupname");
    rule.description = a.value("description");
    rule.fg = parseColor(xml, a.value("color", a.value("foreColor")));
    rule.bg = parseColor(xml, a.value("bgColor"));
    if (a.contains("nativeFont")) {
        bool ok = false;
        const uint mask = a.value("nativeFontMask").toUInt(&ok);
        if (!ok || !rule.font.fromString(a.value("nativeFont")))
            xml.raiseError("规则字体格式错误");
        else
            rule.font.setResolveMask(mask);
    }
    if (a.contains("nativeFontSizeDelta")) {
        bool ok = false;
        rule.fontSizeDelta = a.value("nativeFontSizeDelta").toDouble(&ok);
        if (!ok || !qIsFinite(rule.fontSizeDelta) || qAbs(rule.fontSizeDelta) > 512 || rule.absoluteSize())
            xml.raiseError("规则相对字号无效或与绝对字号冲突");
    }
    if (a.value("type") == "marked") {
        rule.marker = a.value("marker").toInt();
        if (rule.marker < 1 || rule.marker > 8)
            xml.raiseError("标记编号应在 1 到 8 之间");
    } else if (a.value("type") == "matches_text") {
        if (!a.contains("text"))
            xml.raiseError("规则缺少 text");
        rule.text = a.value("text");
        rule.sensitive = flag(xml, a, "case_sensitive", false);
        rule.regex = flag(xml, a, "regex", false);
        rule.bind = a.value("nativeBind");
        if (!rule.bind.isEmpty()) {
            bool ok = false;
            rule.capture = a.value("nativeCapture", "1").toInt(&ok);
            if (!rule.regex || !validBinding(rule.bind) || !ok || rule.capture < 0)
                xml.raiseError("变量名或捕获组无效");
            rule.lockFirst = flag(xml, a, "nativeLockFirst", false);
            rule.bindOnly = flag(xml, a, "nativeBindOnly", false);
        }
        rule.syntax = a.value("nativeSyntax", "pcre2");
        if (rule.syntax != "pcre2" && rule.syntax != "extended" && rule.syntax != "basic")
            xml.raiseError("不支持的正则语法 " + rule.syntax);
    } else {
        xml.raiseError("不支持的过滤规则类型 " + a.value("type"));
    }
    return rule;
}

TatAttributes ruleAttributes(const Rule &rule)
{
    auto a = rule.attributes;
    a["enabled"] = rule.enabled ? "y" : "n";
    a["excluding"] = rule.excluding ? "y" : "n";
    if (!rule.group.isEmpty() || a.contains("groupname") || rule.attributes.isEmpty())
        a["groupname"] = rule.group;
    if (!rule.description.isEmpty() || a.contains("description"))
        a["description"] = rule.description;
    auto color = [&](const QString &key, QColor c) {
        if (c.isValid())
            a[key] = c.name().mid(1);
        else
            a.remove(key);
    };
    // Keep the newer spelling for files using foreColor. The grouped build reads color.
    if (a.contains("color") || !a.contains("foreColor"))
        color("color", rule.fg);
    if (a.contains("foreColor"))
        color("foreColor", rule.fg);
    color("bgColor", rule.bg);
    if (rule.font.resolveMask()) {
        a["nativeFont"] = rule.font.toString();
        a["nativeFontMask"] = QString::number(rule.font.resolveMask());
    } else {
        a.remove("nativeFont");
        a.remove("nativeFontMask");
    }
    if (!rule.absoluteSize() && rule.fontSizeDelta != 0)
        a["nativeFontSizeDelta"] = QString::number(rule.fontSizeDelta, 'g', 15);
    else
        a.remove("nativeFontSizeDelta");
    if (rule.regex && !rule.bind.isEmpty() && !rule.marker) {
        a["nativeBind"] = rule.bind;
        a["nativeCapture"] = QString::number(rule.capture);
        a["nativeLockFirst"] = rule.lockFirst ? "y" : "n";
        a["nativeBindOnly"] = rule.bindOnly ? "y" : "n";
    } else {
        a.remove("nativeBind");
        a.remove("nativeCapture");
        a.remove("nativeLockFirst");
        a.remove("nativeBindOnly");
    }
    if (rule.marker) {
        a["type"] = "marked";
        a["marker"] = QString::number(rule.marker);
        a.remove("text");
        a.remove("regex");
        a.remove("case_sensitive");
        a.remove("nativeSyntax");
    } else {
        a["type"] = "matches_text";
        a["text"] = rule.text;
        a["regex"] = rule.regex ? "y" : "n";
        a["case_sensitive"] = rule.sensitive ? "y" : "n";
        a.remove("marker");
        if (rule.syntax != "pcre2" || a.contains("nativeSyntax"))
            a["nativeSyntax"] = rule.syntax;
    }
    return a;
}
} // namespace

bool loadTat(const QString &path, FilterSet &out, QString &error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = file.errorString();
        return false;
    }
    QXmlStreamReader xml(&file);
    xml.setNamespaceProcessing(false);
    FilterSet parsed;
    int depth = 0;
    bool foundFilters = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto name = xml.qualifiedName();
            if (depth == 0 && name == u"TextAnalysisTool.NET") {
                parsed.attributes = readAttributes(xml);
                parsed.only = flag(xml, parsed.attributes, "showOnlyFilteredLines", false);
            } else if (depth == 1 && name == u"filters" && !foundFilters) {
                parsed.filtersAttributes = readAttributes(xml);
                foundFilters = true;
            } else if (depth == 2 && name == u"filter") {
                parsed.rules.append(readRule(xml));
            } else {
                xml.raiseError("未知或重复节点 " + name.toString());
            }
            ++depth;
        } else if (xml.isEndElement()) {
            --depth;
        } else if (xml.isDTD() || (xml.isCharacters() && !xml.isWhitespace())) {
            xml.raiseError("不支持的 .tat 内容");
        }
    }
    if (xml.hasError() || !foundFilters) {
        error = QString("第 %1 行，%2").arg(xml.lineNumber()).arg(
            xml.hasError() ? xml.errorString() : "缺少 filters 节点");
        return false;
    }
    out = std::move(parsed);
    error.clear();
    return true;
}

bool saveTat(const QString &path, const FilterSet &set, QString &error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(2);
    xml.writeStartDocument("1.0", true);
    auto start = [&](const QString &name, const TatAttributes &attrs) {
        xml.writeStartElement(name);
        for (auto it = attrs.cbegin(); it != attrs.cend(); ++it)
            xml.writeAttribute(it.key(), it.value());
    };
    auto attrs = set.attributes;
    if (!attrs.contains("version"))
        attrs["version"] = "2006-12-04";
    attrs["showOnlyFilteredLines"] = set.only ? "True" : "False";
    start("TextAnalysisTool.NET", attrs);
    start("filters", set.filtersAttributes);
    for (const Rule &rule : set.rules) {
        start("filter", ruleAttributes(rule));
        xml.writeEndElement();
    }
    xml.writeEndDocument();
    if (xml.hasError() || !file.commit()) {
        error = file.error() == QFileDevice::NoError ? QString("写入 XML 失败") : file.errorString();
        return false;
    }
    error.clear();
    return true;
}

namespace {
QString syntaxLabel(const Rule &rule)
{
    if (!rule.regex)
        return "普通文本";
    if (rule.syntax == "extended")
        return "POSIX ERE";
    if (rule.syntax == "basic")
        return "POSIX BRE";
    return "PCRE2";
}

class RuleColorDialog final : public QColorDialog {
public:
    RuleColorDialog(QWidget *parent, const QString &title, QColor color, QColor initial)
        : QColorDialog(color.isValid() ? color : initial, parent), initial_(initial)
    {
        setWindowTitle(title);
        // Qt's HSV plane keeps V unchanged. At V=0 even a drag across the
        // entire plane stays black and emits no currentColorChanged signal.
        // Only hook the Qt widget picker; native dialogs manage their own UI.
        for (auto *part : findChildren<QWidget *>()) {
            if (!QByteArray(part->metaObject()->className()).endsWith("QColorPicker"))
                continue;
            plane_ = part;
            plane_->installEventFilter(this);
            break;
        }
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // Preserve intentional black until the user actually picks a new hue.
        if (watched == plane_ && event->type() == QEvent::MouseButtonPress
            && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton
            && currentColor().value() == 0)
            setCurrentColor(initial_);
        return QColorDialog::eventFilter(watched, event);
    }

private:
    const QColor initial_;
    QWidget *plane_ = nullptr;
};

bool editRule(FilterPanel *parent, Rule &rule, const QList<Rule> &rules, bool adding)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(adding ? "新增规则" : "编辑规则");
    auto *form = new QFormLayout(&dialog);
    auto *group = new QComboBox;
    group->setEditable(true);
    group->setInsertPolicy(QComboBox::NoInsert);
    group->lineEdit()->setPlaceholderText("输入新组名，留空则不分组");
    group->addItem("");
    for (const auto &other : rules)
        if (group->findText(other.group) == -1)
            group->addItem(other.group);
    group->setCurrentText(rule.group);
    form->addRow("分组", group);
    auto *mode = new QComboBox;
    mode->addItems({"普通文本", "PCRE2", "POSIX ERE", "POSIX BRE", "行标记"});
    mode->setCurrentText(rule.marker ? "行标记" : syntaxLabel(rule));
    form->addRow("匹配方式", mode);
    auto *pattern = new QLineEdit(rule.text);
    pattern->setObjectName("rulePattern");
    pattern->setPlaceholderText("输入要匹配的内容");
    pattern->setMinimumWidth(380);
    auto *marker = new QComboBox;
    for (int i = 1; i <= 8; ++i)
        marker->addItem(QString("标记 %1").arg(i));
    marker->setCurrentIndex(qMax(0, rule.marker - 1));
    auto *input = new QHBoxLayout;
    input->addWidget(pattern);
    input->addWidget(marker);
    form->addRow("匹配内容", input);
    auto *bind = new QLineEdit(rule.bind);
    bind->setObjectName("ruleBinding");
    bind->setPlaceholderText("变量名，例如 tid（可选）");
    auto *capture = new QSpinBox;
    capture->setRange(0, 65535);
    capture->setValue(rule.capture);
    capture->setPrefix("捕获组 ");
    capture->setToolTip("0 表示整个匹配，1 表示第 1 组");
    auto *vars = new QHBoxLayout;
    vars->addWidget(bind);
    vars->addWidget(capture);
    form->addRow("绑定变量", vars);
    auto *options = new QHBoxLayout;
    auto *lock = new QCheckBox("锁定首次命中");
    lock->setChecked(rule.lockFirst);
    auto *bindOnly = new QCheckBox("仅赋值");
    bindOnly->setChecked(rule.bindOnly);
    bindOnly->setToolTip("该规则更新变量值，源行不参与包含或排除");
    options->addWidget(lock);
    options->addWidget(bindOnly);
    form->addRow("变量选项", options);
    auto *help = new QLabel;
    help->setWordWrap(true);
    help->setTextFormat(Qt::PlainText);
    form->addRow("", help);
    auto *description = new QLineEdit(rule.description);
    description->setPlaceholderText("选填");
    form->addRow("说明", description);
    auto *checks = new QHBoxLayout;
    auto check = [&](QString name, bool value) {
        auto *box = new QCheckBox(name);
        box->setChecked(value);
        checks->addWidget(box);
        return box;
    };
    auto *enabled = check("启用", rule.enabled);
    auto *exclude = check("排除", rule.excluding);
    auto *sensitive = check("区分大小写", rule.sensitive);
    form->addRow("选项", checks);
    auto *colors = new QHBoxLayout;
    auto addColor = [&](const QString &title, QColor &color, QColor initial) {
        auto *button = new QPushButton;
        auto *clear = new QPushButton("清除");
        clear->setFixedWidth(52);
        clear->setAccessibleName("清除" + title);
        colors->addWidget(button, 1);
        colors->addWidget(clear);
        auto refresh = [button, clear, &color, title] {
            button->setText(title + (color.isValid() ? " " + color.name() : ""));
            QPixmap swatch(14, 14);
            swatch.fill(color.isValid() ? color : QColor(Qt::transparent));
            button->setIcon(QIcon(swatch));
            clear->setEnabled(color.isValid());
        };
        refresh();
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, refresh, title, initial] {
            RuleColorDialog picker(&dialog, title, color, initial);
            if (picker.exec() == QDialog::Accepted) {
                color = picker.selectedColor();
                refresh();
            }
        });
        QObject::connect(clear, &QPushButton::clicked, &dialog, [&, refresh] {
            color = QColor();
            refresh();
        });
    };
    addColor("文字颜色", rule.fg, QColor("#1769bd"));
    addColor("背景颜色", rule.bg, Qt::white);
    form->addRow("颜色", colors);
    auto *fonts = new QHBoxLayout;
    auto *choose = new QPushButton;
    auto *reset = new QPushButton("恢复默认");
    fonts->addWidget(choose, 1);
    fonts->addWidget(reset);
    form->addRow("字体", fonts);
    const QFont base = parent->logFont(); // exclude temporary view zoom
    const qreal defaultPt = base.pointSizeF();
    auto *sizes = new QHBoxLayout;
    auto *sizeMode = new QComboBox;
    sizeMode->setObjectName("ruleSizeMode");
    sizeMode->addItems({"相对", "绝对"});
    auto *size = new QDoubleSpinBox;
    size->setObjectName("ruleSize");
    size->setSuffix(" pt");
    size->setDecimals(2);
    size->setSingleStep(1);
    auto *sizeHint = new QLabel;
    sizes->addWidget(sizeMode);
    sizes->addWidget(size);
    sizes->addWidget(sizeHint,1);
    form->addRow("字号", sizes);
    auto refreshFont = [&] {
        const QSignalBlocker blockMode(sizeMode), blockValue(size);
        const bool absolute = rule.absoluteSize();
        const auto applied = rule.displayFont(base);
        sizeMode->setCurrentIndex(absolute ? 1 : 0);
        size->setRange(absolute ? 1 : -512, 512);
        size->setValue(absolute ? applied.pointSizeF() : rule.fontSizeDelta);
        size->setAccessibleName(absolute ? "绝对字号" : "相对默认字号的增减值");
        sizeHint->setText(absolute ? QString("固定 %1 pt").arg(applied.pointSizeF())
                                   : QString("默认 %1 pt → %2 pt").arg(defaultPt).arg(applied.pointSizeF()));
        reset->setEnabled(rule.hasFont());
        choose->setText((rule.font.resolveMask() & ~QFont::SizeResolved)
            ? QString("%1%2%3").arg(applied.family(), applied.bold() ? "   粗体" : "",
                                    applied.italic() ? "   斜体" : "")
            : QString("选择字体和字形…"));
    };
    auto setSize = [&](bool absolute, qreal value) {
        if (absolute) {
            rule.font.setPointSizeF(value);
            rule.fontSizeDelta = 0;
        } else {
            rule.font.setResolveMask(rule.font.resolveMask() & ~QFont::SizeResolved);
            rule.fontSizeDelta = value;
        }
        refreshFont();
    };
    refreshFont();
    QObject::connect(sizeMode, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        const qreal pt = rule.displayFont(base).pointSizeF();
        setSize(index == 1, index == 1 ? pt : pt - defaultPt);
    });
    QObject::connect(size, &QDoubleSpinBox::valueChanged, &dialog, [&](double value) {
        setSize(sizeMode->currentIndex() == 1, value);
    });
    QObject::connect(choose, &QPushButton::clicked, &dialog, [&] {
        bool ok = false;
        const bool absolute = rule.absoluteSize();
        const QFont font = QFontDialog::getFont(&ok, rule.displayFont(base), &dialog, "规则字体");
        if (!ok)
            return;
        // Include normal weight/style too, to override a bold or italic base font.
        rule.font = QFont(font.family());
        rule.font.setWeight(font.weight());
        rule.font.setStyle(font.style());
        rule.font.setUnderline(font.underline());
        rule.font.setStrikeOut(font.strikeOut());
        setSize(absolute, absolute ? font.pointSizeF() : font.pointSizeF() - defaultPt);
    });
    QObject::connect(reset, &QPushButton::clicked, &dialog, [&] {
        rule.font = QFont();
        rule.fontSizeDelta = 0;
        refreshFont();
    });
    auto *error = new QLabel;
    error->setTextFormat(Qt::PlainText);
    error->setWordWrap(true);
    form->addRow(error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    form->addRow(buttons);
    auto validate = [&] {
        const bool marked = mode->currentIndex() == 4;
        marker->setVisible(marked);
        pattern->setVisible(!marked);
        sensitive->setEnabled(!marked);
        const bool re = !marked && mode->currentIndex() != 0;
        const bool binding = re && !bind->text().isEmpty();
        form->setRowVisible(vars, re);
        form->setRowVisible(options, re);
        capture->setEnabled(binding);
        lock->setEnabled(binding);
        bindOnly->setEnabled(binding);
        exclude->setEnabled(!(binding && bindOnly->isChecked()));
        help->setVisible(!marked);
        help->setText(QString("后续规则用 ${%1} 引用%2命中的%3，正则中按原文匹配")
            .arg(binding ? bind->text() : "tid")
            .arg(binding && lock->isChecked() ? "首次" : "最近一次")
            .arg(capture->value() ? QString("第 %1 组").arg(capture->value()) : "整段"));
        QString why;
        if (!marked && pattern->text().isEmpty()) {
            why = "请输入匹配内容";
        } else if (binding && !validBinding(bind->text())) {
            why = "变量名使用字母、数字和下划线，首字符不能是数字";
        } else if (mode->currentIndex() == 1 && !pattern->text().contains("${")) {
            const QRegularExpression regex(pattern->text());
            if (regex.isValid() && binding && capture->value() > regex.captureCount())
                why = QString("当前正则只有 %1 个捕获组").arg(regex.captureCount());
            if (!regex.isValid())
                why = QString("正则错误（位置 %1）  %2")
                    .arg(regex.patternErrorOffset() + 1).arg(regex.errorString());
        }
        error->setText(why);
        error->setVisible(!why.isEmpty());
        buttons->button(QDialogButtonBox::Ok)->setEnabled(why.isEmpty());
    };
    QObject::connect(bind, &QLineEdit::textChanged, &dialog, validate);
    QObject::connect(lock, &QCheckBox::toggled, &dialog, validate);
    QObject::connect(bindOnly, &QCheckBox::toggled, &dialog, validate);
    QObject::connect(capture, &QSpinBox::valueChanged, &dialog, validate);
    QObject::connect(pattern, &QLineEdit::textChanged, &dialog, validate);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, validate);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    validate();
    pattern->selectAll();
    (rule.marker ? static_cast<QWidget *>(marker) : static_cast<QWidget *>(pattern))->setFocus();
    if (dialog.exec() != QDialog::Accepted)
        return false;
    const int type = mode->currentIndex();
    rule.group = group->currentText();
    rule.text = type == 4 ? QString() : pattern->text();
    rule.description = description->text();
    rule.enabled = enabled->isChecked();
    rule.excluding = exclude->isChecked();
    rule.sensitive = type != 4 && sensitive->isChecked();
    rule.marker = type == 4 ? marker->currentIndex() + 1 : 0;
    rule.regex = type >= 1 && type <= 3;
    rule.bind = rule.regex ? bind->text() : QString();
    rule.capture = rule.bind.isEmpty() ? 1 : capture->value();
    rule.lockFirst = !rule.bind.isEmpty() && lock->isChecked();
    rule.bindOnly = !rule.bind.isEmpty() && bindOnly->isChecked();
    rule.syntax = type == 2 ? "extended" : type == 3 ? "basic" : "pcre2";
    return true;
}

int indexOf(QTreeWidgetItem *item)
{
    return item && item->parent() ? item->data(0, Qt::UserRole).toInt() : -1;
}

QString groupName(QTreeWidgetItem *item)
{
    return item ? item->data(0, Qt::UserRole).toString() : QString();
}
} // namespace

FilterPanel::FilterPanel(QWidget *parent) : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *bar = new QToolBar;
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    layout->addWidget(bar);
    summary_ = new QLabel;
    summary_->setContentsMargins(10, 2, 10, 2);
    bar->addWidget(summary_);
    bar->addSeparator();

    tree_ = new QTreeWidget;
    tree_->setAccessibleName("分组过滤规则");
    tree_->setObjectName("filterTree");
    tree_->setHeaderLabels({"规则", "类型", "条件", "命中"});
    tree_->setIndentation(18);
    tree_->setUniformRowHeights(true);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->setColumnWidth(1, 130);
    tree_->setColumnWidth(2, 165);
    tree_->setColumnWidth(3, 100);
    tree_->headerItem()->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(tree_, 1);
    setFocusProxy(tree_);
    auto action = [&](QString text, QKeySequence key, auto callback) {
        auto *a = bar->addAction(text, this, callback);
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        tree_->addAction(a);
        return a;
    };
    auto *add = action("新增", Qt::Key_Insert, [this] { addRule(); });
    edit_ = action("编辑", Qt::Key_F2, &FilterPanel::editSelected);
    remove_ = action("删除", Qt::Key_Delete, &FilterPanel::deleteSelected);
    bar->addSeparator();
    up_ = action("上移", Qt::ALT | Qt::Key_Up, [this] { moveSelected(-1); });
    down_ = action("下移", Qt::ALT | Qt::Key_Down, [this] { moveSelected(1); });
    bar->addSeparator();
    disable_ = action("全部停用", {}, &FilterPanel::disableAll);
    action("折叠", {}, [this] { tree_->collapseAll(); });
    action("展开", {}, [this] { tree_->expandAll(); });
    connect(tree_, &QTreeWidget::itemChanged, this, &FilterPanel::checked);
    connect(tree_, &QTreeWidget::currentItemChanged, this, &FilterPanel::updateActions);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
        if (item->parent())
            editSelected();
    });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this, add](QPoint p) {
        tree_->setCurrentItem(tree_->itemAt(p));
        QMenu menu(this);
        menu.addActions({add, edit_, remove_});
        menu.addSeparator();
        menu.addActions({up_, down_, disable_});
        menu.exec(tree_->viewport()->mapToGlobal(p));
    });
    rebuild();
}

void FilterPanel::setFilters(const FilterSet &set)
{
    set_ = set;
    rebuild(-1, true);
}

void FilterPanel::setCounts(const QList<int> &counts)
{
    const QSignalBlocker block(tree_);
    for (int i = 0; i < leaves_.size(); ++i) {
        const int n = counts.value(i, -1);
        leaves_[i]->setText(3, n >= 0 && set_.rules.at(i).enabled
                               ? QLocale().toString(n) : QString());
    }
}

void FilterPanel::updateGroup(QTreeWidgetItem *item)
{
    int on = 0;
    for (int i = 0; i < item->childCount(); ++i)
        on += item->child(i)->checkState(0) == Qt::Checked;
    item->setCheckState(0, !on ? Qt::Unchecked :
                           on == item->childCount() ? Qt::Checked : Qt::PartiallyChecked);
    item->setText(1, QString("%1 / %2").arg(on).arg(item->childCount()));
}

void FilterPanel::updateSummary()
{
    int on = 0;
    for (const auto &rule : std::as_const(set_.rules))
        on += rule.enabled;
    summary_->setText(QString("<b>过滤规则</b>　%1 / %2 启用　%3 组")
                          .arg(on).arg(set_.rules.size()).arg(tree_->topLevelItemCount()));
    disable_->setEnabled(on);
}

void FilterPanel::rebuild(int selectIndex, bool reset)
{
    const QSignalBlocker block(tree_);
    QSet<QString> collapsed;
    if (!reset) {
        for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
            auto *item = tree_->topLevelItem(i);
            if (!item->isExpanded())
                collapsed.insert(groupName(item));
        }
    }
    tree_->clear();
    leaves_.clear();
    QMap<QString, QTreeWidgetItem *> groups;
    for (int i = 0; i < set_.rules.size(); ++i) {
        const Rule &rule = set_.rules.at(i);
        auto *&group = groups[rule.group];
        if (!group) {
            group = new QTreeWidgetItem(tree_);
            group->setData(0, Qt::UserRole, rule.group);
            group->setText(0, rule.group.isEmpty() ? "未分组" : rule.group);
            QFont bold = tree_->font();
            bold.setBold(true);
            group->setFont(0, bold);
            group->setExpanded(!collapsed.contains(rule.group));
        }
        auto *leaf = new QTreeWidgetItem(group);
        leaves_.append(leaf);
        leaf->setData(0, Qt::UserRole, i);
        leaf->setCheckState(0, rule.enabled ? Qt::Checked : Qt::Unchecked);
        QString key = i < 26 ? QString(QChar('A' + i)) : QString::number(i + 1);
        const QString text = rule.marker ? QString("标记 %1").arg(rule.marker) : rule.text;
        const QString binding = rule.bind.isEmpty() ? "" :
            QString("→  %1 [%2]%3").arg(rule.bind).arg(rule.capture)
                .arg(rule.lockFirst ? " 首次" : "");
        leaf->setText(0, key + "    " + binding + (binding.isEmpty() ? "" : "    ") +
                         (rule.description.isEmpty() ? text : rule.description + "   ·   " + text));
        leaf->setToolTip(0, Qt::convertFromPlainText(text, Qt::WhiteSpacePre));
        leaf->setText(1, rule.marker ? QString("行标记") : syntaxLabel(rule));
        leaf->setText(2, QString(rule.bindOnly ? "仅赋值" : rule.excluding ? "排除" : "包含") +
                      (rule.sensitive ? " · 区分大小写" : ""));
        leaf->setTextAlignment(3, Qt::AlignRight | Qt::AlignVCenter);
        if (rule.fg.isValid())
            leaf->setForeground(0, rule.fg);
        if (rule.bg.isValid())
            leaf->setBackground(0, rule.bg);
        if (rule.font.resolveMask()) {
            QFont preview = rule.font.resolve(tree_->font());
            if (tree_->font().pointSizeF() > 0)
                preview.setPointSizeF(tree_->font().pointSizeF());
            leaf->setFont(0, preview);
        }
    }
    for (auto *item : std::as_const(groups))
        updateGroup(item);
    if (auto *item = leaves_.value(selectIndex)) {
        item->parent()->setExpanded(true);
        tree_->setCurrentItem(item);
        tree_->scrollToItem(item);
    }
    updateSummary();
    updateActions();
}

int FilterPanel::selectedIndex() const
{
    return indexOf(tree_->currentItem());
}

void FilterPanel::updateActions()
{
    auto *item = tree_->currentItem();
    edit_->setEnabled(item);
    edit_->setText(item && !item->parent() ? "组改名" : "编辑");
    remove_->setEnabled(item);
    int position = -1, size = 0;
    if (item) {
        auto *parent = item->parent() ? item->parent() : tree_->invisibleRootItem();
        position = parent->indexOfChild(item);
        size = parent->childCount();
    }
    up_->setEnabled(position > 0);
    down_->setEnabled(position >= 0 && position + 1 < size);
}

void FilterPanel::checked(QTreeWidgetItem *item)
{
    {
        const QSignalBlocker block(tree_);
        bool on = item->checkState(0) == Qt::Checked;
        if (item->parent()) {
            set_.rules[indexOf(item)].enabled = on;
            updateGroup(item->parent());
        } else {
            for (int i = 0; i < item->childCount(); ++i) {
                auto *child = item->child(i);
                set_.rules[indexOf(child)].enabled = on;
                child->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
            }
            updateGroup(item);
        }
        setCounts({});
        updateSummary();
    }
    emit changed();
}

void FilterPanel::toggleRule(int index)
{
    auto *item = leaves_.value(index);
    if (item)
        item->setCheckState(0, set_.rules.at(index).enabled ? Qt::Unchecked : Qt::Checked);
}

void FilterPanel::disableAll()
{
    if (!disable_->isEnabled())
        return;
    {
        const QSignalBlocker block(tree_);
        for (int i = 0; i < leaves_.size(); ++i) {
            set_.rules[i].enabled = false;
            leaves_[i]->setCheckState(0, Qt::Unchecked);
        }
        for (int i = 0; i < tree_->topLevelItemCount(); ++i)
            updateGroup(tree_->topLevelItem(i));
        setCounts({});
        updateSummary();
    }
    emit changed();
}

void FilterPanel::modified(int index)
{
    rebuild(index);
    emit changed();
}

void FilterPanel::addRule(Rule preset)
{
    auto *item = tree_->currentItem();
    if (item && preset.group.isEmpty())
        preset.group = groupName(item->parent() ? item->parent() : item);
    if (editRule(this, preset, set_.rules, true)) {
        set_.rules.append(preset);
        modified(set_.rules.size() - 1);
    }
}

void FilterPanel::editSelected()
{
    const int index = selectedIndex();
    if (index >= 0) {
        Rule candidate = set_.rules.at(index);
        if (editRule(this, candidate, set_.rules, false) &&
            (!(candidate == set_.rules.at(index)) ||
             candidate.font.resolveMask() != set_.rules.at(index).font.resolveMask())) {
            set_.rules[index] = std::move(candidate);
            modified(index);
        }
    } else if (auto *item = tree_->currentItem()) {
        bool ok = false;
        const auto original = groupName(item);
        const auto name = QInputDialog::getText(this, "重命名分组", "组名（留空则不分组）",
                                                QLineEdit::Normal, original, &ok);
        if (!ok || name == original)
            return;
        for (const auto &r : std::as_const(set_.rules)) {
            if (r.group == name) {
                if (QMessageBox::question(this, "合并分组", "组名已存在，要合并两组规则吗？")
                    != QMessageBox::Yes)
                    return;
                break;
            }
        }
        for (Rule &rule : set_.rules)
            if (rule.group == original)
                rule.group = name;
        modified(indexOf(item->child(0)));
    }
}

void FilterPanel::deleteSelected()
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    int index = selectedIndex();
    if (index >= 0) {
        set_.rules.removeAt(index);
    } else {
        if (QMessageBox::question(this, "删除分组",
                QString("删除所选组及其 %1 条规则？").arg(item->childCount()),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        const auto name = groupName(item);
        set_.rules.removeIf([&](const Rule &r) { return r.group == name; });
        index = 0;
    }
    modified(qMin(index, int(set_.rules.size()) - 1));
}

void FilterPanel::moveSelected(int direction)
{
    auto *item = tree_->currentItem();
    if (!item)
        return;
    if (auto *group = item->parent()) {
        const int next = indexOf(group->child(group->indexOfChild(item) + direction));
        if (next >= 0) {
            set_.rules.swapItemsAt(indexOf(item), next);
            modified(next);
        }
    } else {
        auto *other = tree_->topLevelItem(tree_->indexOfTopLevelItem(item) + direction);
        if (!other)
            return;
        // Swap the two groups as blocks at the first group's position.
        auto *first = direction < 0 ? other : item;
        auto *second = direction < 0 ? item : other;
        int insert = indexOf(first->child(0));
        QList<Rule> moved;
        for (auto *group : {second, first})
            for (int i = 0; i < group->childCount(); ++i)
                moved.append(set_.rules.at(indexOf(group->child(i))));
        const auto a = groupName(first), b = groupName(second);
        set_.rules.removeIf([&](const Rule &r) { return r.group == a || r.group == b; });
        for (const Rule &rule : std::as_const(moved))
            set_.rules.insert(insert++, rule);
        rebuild();
        for (int i = 0; i < tree_->topLevelItemCount(); ++i)
            if (groupName(tree_->topLevelItem(i)) == (direction < 0 ? b : a))
                tree_->setCurrentItem(tree_->topLevelItem(i));
        emit changed();
    }
}
