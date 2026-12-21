#include "archivelogs.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cerrno>
#include <memory>
#include <archive.h>
#include <archive_entry.h>
#include <zip.h>

namespace {
constexpr quint64 maxBytes = 2ULL * 1024 * 1024 * 1024;
constexpr int blockSize = 256 * 1024;

struct Compression {
    const char *extension;
    int filter;
    int (*enable)(archive *);
    bool singleFile;
};
const Compression compressions[] = {
    {"gz",   ARCHIVE_FILTER_GZIP,  archive_read_support_filter_gzip,  true},
    {"tgz",  ARCHIVE_FILTER_GZIP,  archive_read_support_filter_gzip,  false},
    {"bz2",  ARCHIVE_FILTER_BZIP2, archive_read_support_filter_bzip2, true},
    {"tbz",  ARCHIVE_FILTER_BZIP2, archive_read_support_filter_bzip2, false},
    {"tbz2", ARCHIVE_FILTER_BZIP2, archive_read_support_filter_bzip2, false},
    {"xz",   ARCHIVE_FILTER_XZ,    archive_read_support_filter_xz,    true},
    {"txz",  ARCHIVE_FILTER_XZ,    archive_read_support_filter_xz,    false},
    {"zst",  ARCHIVE_FILTER_ZSTD,  archive_read_support_filter_zstd,  true},
    {"tzst", ARCHIVE_FILTER_ZSTD,  archive_read_support_filter_zstd,  false},
    {"lz4",  ARCHIVE_FILTER_LZ4,   archive_read_support_filter_lz4,   true},
    {"tlz4", ARCHIVE_FILTER_LZ4,   archive_read_support_filter_lz4,   false}
};

const Compression *compression(QStringView suffix) {
    for (const auto &c : compressions)
        if (!suffix.compare(QLatin1String(c.extension), Qt::CaseInsensitive)) return &c;
    return nullptr;
}

bool safeMember(const QString &name) {
    return !name.isEmpty() && !name.endsWith('/') && !name.startsWith('/') &&
           !name.contains('\\') && !name.split('/').contains("..");
}

QString zipError(const char *message) {
    return QStringLiteral("ZIP 读取失败    ") + QString::fromUtf8(message);
}

ArchiveLog readZip(const QString &path, const QString &member, const std::atomic_bool &stop)
{
    ArchiveLog result;
    if (stop) return result;
    int code = 0;
    std::unique_ptr<zip_t,decltype(&zip_discard)> zip(
        zip_open(QDir::toNativeSeparators(path).toUtf8().constData(), ZIP_RDONLY, &code), zip_discard);
    if (!zip) {
        zip_error_t error;
        zip_error_init_with_code(&error,code);
        result.error = zipError(zip_error_strerror(&error));
        zip_error_fini(&error);
        return result;
    }
    if (member.isEmpty()) {
        auto count = zip_get_num_entries(zip.get(),0);
        for (zip_int64_t i = 0; i < count; ++i) {
            if (stop) return {};
            const char *name = zip_get_name(zip.get(),i,0);
            if (!name) continue;
            const auto entry = QString::fromUtf8(name);
            if (safeMember(entry)) result.entries << entry;
        }
        if (result.entries.isEmpty()) result.error = "ZIP 中没有可打开的文件";
        return result;
    }
    zip_stat_t stat;
    zip_stat_init(&stat);
    if (zip_stat(zip.get(),member.toUtf8().constData(),0,&stat) < 0) {
        result.error = zipError(zip_strerror(zip.get()));
        return result;
    }
    if (stat.encryption_method != ZIP_EM_NONE) {
        result.error = "此文件已加密，请先解密后打开";
        return result;
    }
    if (!(stat.valid & ZIP_STAT_SIZE) || stat.size > maxBytes) {
        result.error = "文件大小未知或超过 2 GiB，请单独解压该文件后打开";
        return result;
    }
    std::unique_ptr<zip_file_t,decltype(&zip_fclose)> file(
        zip_fopen_index(zip.get(),stat.index,0),zip_fclose);
    if (!file) {
        result.error = zipError(zip_strerror(zip.get()));
        return result;
    }
    const auto size = qsizetype(stat.size);
    QByteArray bytes(size,Qt::Uninitialized);
    qsizetype at = 0;
    while (at < size) {
        if (stop) return {};
        auto n = zip_fread(file.get(),bytes.data()+at,std::min<qsizetype>(size-at,1024*1024));
        if (n <= 0) {
            result.error = n < 0 ? zipError(zip_file_strerror(file.get())) : QString("ZIP 内文件不完整");
            return result;
        }
        at += n;
    }
    char extra;
    if (zip_fread(file.get(),&extra,1) != 0 || zip_fclose(file.release()) != 0) {
        result.error = "ZIP 内文件大小或校验和不符";
        return result;
    }
    result.bytes = std::move(bytes);
    return result;
}

// QFile gives libarchive Unicode paths and a cancellation point while skipping
// large entries in a streaming tarball. A seek callback is essential for 7z.
struct Input {
    QFile file;
    const std::atomic_bool &stop;
    QByteArray block = QByteArray(blockSize,Qt::Uninitialized);

    static la_ssize_t read(archive *a, void *data, const void **out) {
        auto &in = *static_cast<Input *>(data);
        if (in.stop) return -1;
        *out = in.block.data();
        const auto n = in.file.read(in.block.data(),in.block.size());
        if (n < 0) archive_set_error(a,EIO,"%s",qPrintable(in.file.errorString()));
        return n;
    }
    static la_int64_t seek(archive *, void *data, la_int64_t offset, int origin) {
        auto &in = *static_cast<Input *>(data);
        if (in.stop) return ARCHIVE_FATAL;
        const auto size = in.file.size();
        const auto base = origin == SEEK_CUR ? in.file.pos() : origin == SEEK_END ? size : 0;
        if (base < 0 || offset < -base || offset > size-base) return ARCHIVE_FATAL;
        return in.file.seek(base+offset) ? base+offset : ARCHIVE_FATAL;
    }
    static la_int64_t skip(archive *a, void *data, la_int64_t distance) {
        if (distance <= 0) return 0;
        return seek(a,data,distance,SEEK_CUR) >= 0 ? distance : 0;
    }
};

ArchiveLog failure(const QString &message) {
    ArchiveLog result;
    result.error = message;
    return result;
}

ArchiveLog readOther(const QString &path, const QString &member, const std::atomic_bool &stop) {
    Input in{QFile(path),stop};
    if (!in.file.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        return failure(in.file.errorString());
    std::unique_ptr<archive,decltype(&archive_read_free)> handle(archive_read_new(),archive_read_free);
    auto *a = handle.get();
    if (!a) throw std::bad_alloc();
    auto error = [a] {
        auto detail = archive_error_string(a);
        return failure(detail ? QString("压缩包读取失败    %1").arg(QString::fromUtf8(detail))
                              : QString("压缩包已损坏或不支持此压缩方式"));
    };

    const auto suffix = QFileInfo(path).suffix().toLower();
    const auto *codec = compression(suffix);
    const bool allowRaw = codec && codec->singleFile &&
        !path.chopped(suffix.size()+1).endsWith(".tar",Qt::CaseInsensitive);
    if (suffix == "7z") {
        archive_read_support_format_7zip(a);
    } else if (suffix == "rar") {
        archive_read_support_format_rar(a);
        archive_read_support_format_rar5(a);
    } else {
        // Only allow built-in decoders. A warning can mean an external tool
        // would be required, which is not part of the app's runtime.
        if (codec && codec->enable(a) != ARCHIVE_OK)
            return failure("当前版本缺少此格式的解压支持");
        archive_read_support_format_tar(a);
        if (allowRaw) {
            archive_read_support_format_raw(a);
            archive_read_support_format_empty(a);
        }
    }
    archive_read_set_seek_callback(a,Input::seek);
    if (archive_read_open2(a,&in,nullptr,Input::read,Input::skip,nullptr) != ARCHIVE_OK)
        return error();
    if (codec && archive_filter_code(a,0) != codec->filter)
        return failure("压缩文件格式与后缀不符");

    ArchiveLog result;
    archive_entry *entry = nullptr;
    while (!stop) {
        const int status = archive_read_next_header(a,&entry);
        if (status == ARCHIVE_EOF) {
            if (allowRaw && archive_format(a) == ARCHIVE_FORMAT_EMPTY && member.isEmpty()) return {};
            if (member.isEmpty() && !result.entries.isEmpty()) return result;
            return failure(member.isEmpty() ? "压缩包中没有可打开的文件" : "压缩包中找不到所选文件");
        }
        if ((status != ARCHIVE_OK && status != ARCHIVE_WARN) || !entry) return error();
        const bool raw = archive_format(a) == ARCHIVE_FORMAT_RAW;
        if (!raw) {
            if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_hardlink(entry)) continue;
            QString name;
            if (const char *utf8 = archive_entry_pathname_utf8(entry))
                name = QString::fromUtf8(utf8);
            else if (const wchar_t *wide = archive_entry_pathname_w(entry))
                name = QString::fromWCharArray(wide);
            else if (const char *local = archive_entry_pathname(entry))
                name = QString::fromLocal8Bit(local);
            else return error();
            name.replace('\\','/');
            qsizetype start = 0;
            while (QStringView(name).sliced(start).startsWith(u"./")) start += 2;
            if (start) name.remove(0,start);
            if (!safeMember(name)) continue;
            if (member.isEmpty()) {
                result.entries << name;
                continue;
            }
            if (name != member) continue;
        } else if (!allowRaw || !member.isEmpty()) {
            return failure("压缩包中找不到所选文件");
        }
        if (archive_entry_is_encrypted(entry)) return failure("此文件已加密，请先解密后打开");
        const auto expected = archive_entry_size_is_set(entry) ? archive_entry_size(entry) : -1;
        if (expected > qint64(maxBytes)) return failure("文件超过 2 GiB，请单独解压该文件后打开");
        QByteArray chunk(blockSize,Qt::Uninitialized);
        while (!stop) {
            auto n = archive_read_data(a,chunk.data(),chunk.size());
            if (n < 0) return error();
            if (n == 0) {
                if (expected >= 0 && result.bytes.size() != expected) return failure("压缩包内文件不完整");
                return result;
            }
            if (quint64(result.bytes.size()) + n > maxBytes)
                return failure("文件超过 2 GiB，请单独解压该文件后打开");
            result.bytes.append(chunk.constData(),n);
        }
    }
    return {};
}
}

QString archiveFilePatterns() {
    QStringList patterns;
    auto add = [&](const QString &extension) {
        patterns << "*."+extension << "*."+extension.toUpper();
    };
    for (auto ext : {"zip","7z","rar","tar"}) add(ext);
    for (const auto &c : compressions) add(c.extension);
    return patterns.join(' ');
}

bool isArchivePath(QStringView path) {
    auto dot = path.lastIndexOf('.');
    if (dot < 0) return false;
    auto suffix = path.sliced(dot+1);
    return !suffix.compare(u"zip",Qt::CaseInsensitive) || !suffix.compare(u"rar",Qt::CaseInsensitive)
        || !suffix.compare(u"7z",Qt::CaseInsensitive) || !suffix.compare(u"tar",Qt::CaseInsensitive)
        || compression(suffix);
}

QString containingArchive(const QString &path, bool checkFile) {
    // A directory can also be named *.zip. Filesystem checks belong on the loader thread.
    for (qsizetype i = path.indexOf('/'); i >= 0; i = path.indexOf('/',i+1)) {
        if (isArchivePath(QStringView(path).left(i)) && (!checkFile || QFileInfo(path.left(i)).isFile()))
            return path.left(i);
    }
    return {};
}

ArchiveLog readArchiveLog(const QString &path, const QString &member, const std::atomic_bool &stop)
try {
    if (stop) return {};
    if (!member.isEmpty() && !safeMember(member))
        return failure("压缩包内的文件路径无效");
    if (!member.isEmpty() && isArchivePath(member))
        return failure("请先单独解压内层压缩包再打开");
    if (path.endsWith(".zip",Qt::CaseInsensitive)) return readZip(path,member,stop);
    return readOther(path,member,stop);
} catch (const std::bad_alloc &) {
    return failure("内存不足，无法读取压缩文件");
}
