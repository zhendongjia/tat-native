#pragma once

#include <QStringList>
#include <atomic>

class QMimeData;
class QWidget;

struct ArchiveLog {
    QStringList entries;
    QByteArray bytes;
    QString error;
};

QString archiveFilePatterns();
bool isArchivePath(QStringView path);
QString containingArchive(const QString &path, bool checkFile = true);

// With no member, list the container or decode a standalone compressed log.
// Never extract archive-supplied paths to the filesystem.
ArchiveLog readArchiveLog(const QString &path, const QString &member, const std::atomic_bool &stop);
QString chooseArchiveLog(QWidget *parent, const QString &archive, const QStringList &entries);
QString copiedArchiveLog(const QMimeData *mime);
