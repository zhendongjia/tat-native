#pragma once

#include "filters.h"
#include <QStringList>

struct RuleLoad {
    QStringList paths;
    bool merge = false;
};

struct FileRule {
    QString pattern;
    RuleLoad load;
    bool enabled = true;
    bool regex = false;
    QString error() const;
    bool matches(const QString &fileName) const;
};

struct RuleBundle {
    FilterSet filters;
    QStringList paths;
    bool combined = false;

    bool append(const QStringList &files, QString &error);
    bool contains(const QString &path) const;
};

QList<FileRule> readFileRules();
bool writeFileRules(const QList<FileRule> &rules);
RuleLoad matchFileRules(const QList<FileRule> &rules, const QString &path);
bool chooseRuleLoad(QWidget *parent, RuleLoad &load);
bool configureFileRules(QWidget *parent, const QString &currentLog);
