#pragma once

#include <QStringList>
#include <atomic>

class QMimeData;
class QWidget;

struct ZipLog {
    QStringList entries;
    QByteArray bytes;
    QString error;
};

// An empty member requests a listing. Reading goes directly to memory, never
// through files named by an archive.
ZipLog readZipLog(const QString &path, const QString &member, const std::atomic_bool &stop);
QString chooseZipLog(QWidget *parent, const QString &archive, const QStringList &entries);
QString copiedZipLog(const QMimeData *mime);
