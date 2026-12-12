#pragma once

#include <QColor>
#include <QFont>
#include <QList>
#include <QMap>
#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QAction;

using TatAttributes = QMap<QString, QString>;

struct Rule {
    bool enabled = true;
    bool excluding = false;
    bool regex = false;
    bool sensitive = false;
    QString text, group, description;
    QColor fg, bg;
    QString syntax = QStringLiteral("pcre2");
    QFont font;
    QString bind;
    int capture = 1;
    bool lockFirst = false;
    bool bindOnly = false;
    int marker = 0; // 0 = text, 1..8 = marker
    TatAttributes attributes;
    bool operator==(const Rule &) const = default;
};

struct FilterSet {
    QList<Rule> rules; // XML order, including non-contiguous members of the same group
    bool only = false;
    TatAttributes attributes, filtersAttributes;
    bool operator==(const FilterSet &) const = default;
};

bool loadTat(const QString &path, FilterSet &out, QString &error);
bool saveTat(const QString &path, const FilterSet &set, QString &error);

class FilterPanel final : public QWidget {
    Q_OBJECT
public:
    explicit FilterPanel(QWidget *parent = nullptr);
    void setFilters(const FilterSet &set);
    FilterSet filters() const { return set_; }
    void setCounts(const QList<int> &counts);
    void addRule(Rule preset = {});
    void toggleRule(int index);
    void disableAll();

signals:
    void changed();

private:
    void rebuild(int selectIndex = -1, bool reset = false);
    void updateGroup(QTreeWidgetItem *item);
    void updateSummary();
    void updateActions();
    void checked(QTreeWidgetItem *item);
    void editSelected();
    void deleteSelected();
    void moveSelected(int direction);
    void modified(int index);
    int selectedIndex() const;

    FilterSet set_;
    QTreeWidget *tree_;
    QList<QTreeWidgetItem *> leaves_;
    QLabel *summary_;
    QAction *edit_, *remove_, *up_, *down_, *disable_;
};
