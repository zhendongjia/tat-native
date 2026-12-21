#include "archivelogs.h"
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
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#endif

QString chooseArchiveLog(QWidget *parent, const QString &archive, const QStringList &entries) {
    QDialog dialog(parent);
    dialog.setFont(parent->font());
    dialog.setObjectName("archivePicker");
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

QString copiedArchiveLog(const QMimeData *mime) {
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
    if (QDir::isAbsolutePath(path) && !containingArchive(path,false).isEmpty()) return path;
#else
    Q_UNUSED(mime);
#endif
    return {};
}
