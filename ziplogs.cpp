#include "ziplogs.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QVBoxLayout>
#include <algorithm>
#include <cstring>
#include <memory>
#include <zip.h>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#endif

namespace {
QString zipError(const char *message) {
    return QStringLiteral("ZIP 读取失败    ") + QString::fromUtf8(message);
}
}

ZipLog readZipLog(const QString &path, const QString &member, const std::atomic_bool &stop)
try {
    ZipLog result;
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
            if (!entry.isEmpty() && !entry.endsWith('/') && !entry.startsWith('/') &&
                !entry.contains('\\') && !entry.split('/').contains("..")) result.entries << entry;
        }
        if (result.entries.isEmpty()) result.error = "ZIP 中没有可打开的文件";
        return result;
    }
    if (member.endsWith(".zip",Qt::CaseInsensitive)) {
        result.error = "请先单独解压内层 ZIP 再打开";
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
    // Limit a single expansion, independent of the size of the ZIP64 container.
    constexpr zip_uint64_t limit = 2ULL * 1024 * 1024 * 1024;
    if (!(stat.valid & ZIP_STAT_SIZE) || stat.size > limit) {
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
} catch (const std::bad_alloc &) {
    ZipLog failure;
    failure.error = "内存不足，无法读取 ZIP";
    return failure;
}

QString chooseZipLog(QWidget *parent, const QString &archive, const QStringList &entries) {
    QDialog dialog(parent);
    dialog.setFont(parent->font());
    dialog.setObjectName("zipPicker");
    dialog.setWindowTitle("打开压缩包内的文件");
    dialog.resize(760,510);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16,14,16,14);
    layout->setSpacing(10);
    auto *header = new QLabel;
    auto font = dialog.font();
    font.setBold(true);
    header->setFont(font);
    header->setTextFormat(Qt::PlainText);
    header->setToolTip(QDir::toNativeSeparators(archive));
    layout->addWidget(header);
    auto *search = new QLineEdit;
    search->setPlaceholderText("搜索文件名或包内路径");
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    QStringListModel model(entries);
    QSortFilterProxyModel filtered;
    filtered.setSourceModel(&model);
    filtered.setFilterCaseSensitivity(Qt::CaseInsensitive);
    auto *list = new QListView;
    list->setStyleSheet("QListView {background:white; color:#203246; border:1px solid #c9d6e6;}"
                        "QListView::item {padding:5px 8px;}"
                        "QListView::item:selected {background:#dfedff; color:#114984;}");
    list->setUniformItemSizes(true);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setModel(&filtered);
    list->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(list);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel);
    auto *open = buttons->button(QDialogButtonBox::Open);
    open->setDefault(true);
    open->setText("打开");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    auto *footer = new QHBoxLayout;
    footer->addWidget(new QLabel("回车或双击打开选中的文件"));
    footer->addStretch();
    footer->addWidget(buttons);
    layout->addLayout(footer);
    auto update = [&] {
        filtered.setFilterFixedString(search->text());
        list->setCurrentIndex(filtered.index(0,0));
        open->setEnabled(filtered.rowCount() > 0);
        header->setText(QString("%1    ·    %2 / %3 个文件")
            .arg(QFileInfo(archive).fileName()).arg(filtered.rowCount()).arg(entries.size()));
    };
    QObject::connect(search,&QLineEdit::textChanged,&dialog,update);
    QObject::connect(list,&QListView::activated,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(list,&QListView::customContextMenuRequested,&dialog,[&](QPoint pos){
        const auto index = list->indexAt(pos);
        if (!index.isValid()) return;
        list->setCurrentIndex(index);
        QMenu menu(&dialog);
        menu.addAction("用 TAT Native 打开",&dialog,&QDialog::accept);
        menu.exec(list->viewport()->mapToGlobal(pos));
    });
    update();
    search->setFocus();
    return dialog.exec() == QDialog::Accepted ? list->currentIndex().data().toString() : QString();
}

QString copiedZipLog(const QMimeData *mime) {
#ifdef Q_OS_WIN
    // Compressed Folders exports a parent PIDL plus relative child PIDLs,
    // without a filesystem path. Validate both lists before calling Shell.
    const auto bytes = mime->data("application/x-qt-windows-mime;value=\"Shell IDList Array\"");
    if (bytes.size() < 3*qsizetype(sizeof(UINT))) return {};
    UINT header[3];
    std::memcpy(header,bytes.constData(),sizeof(header));
    if (header[0] != 1) return {};
    auto pidl = [&](UINT offset) -> PCUIDLIST_RELATIVE {
        if (offset < sizeof(header)) return nullptr;
        qsizetype at = offset;
        while (at <= bytes.size()-2) {
            USHORT len;
            std::memcpy(&len,bytes.constData()+at,sizeof(len));
            if (!len) return reinterpret_cast<PCUIDLIST_RELATIVE>(bytes.constData()+offset);
            if (len < 2) break;
            at += len;
        }
        return nullptr;
    };
    auto parent = pidl(header[1]), child = pidl(header[2]);
    if (!parent || !child) return {};
    auto *full = ILCombine(parent,child);
    if (!full) return {};
    PWSTR raw = nullptr;
    const auto hr = SHGetNameFromIDList(full,SIGDN_DESKTOPABSOLUTEPARSING,&raw);
    ILFree(full);
    if (FAILED(hr)) return {};
    const auto path = QDir::fromNativeSeparators(QString::fromWCharArray(raw));
    CoTaskMemFree(raw);
    if (path.contains(".zip/",Qt::CaseInsensitive) && QDir::isAbsolutePath(path)) return path;
#else
    Q_UNUSED(mime);
#endif
    return {};
}
