#include "ArchiveTab.h"
#include "common.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QPushButton>
#include <QTextStream>
#include <QVBoxLayout>

ArchiveTab::ArchiveTab(QWidget *parent)
    : QWidget(parent)
{
    usageLabel = new QLabel;
    QPushButton *refreshButton = new QPushButton("Refresh");

    clipTable = new QTableWidget(0, 5);
    clipTable->setHorizontalHeaderLabels({"Event", "Camera", "Frames", "Emergency", "File"});
    clipTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    clipTable->verticalHeader()->setVisible(false);
    clipTable->setEditTriggers(QAbstractItemView::NoEditTriggers);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(usageLabel);
    layout->addWidget(refreshButton);
    layout->addWidget(new QLabel("Saved clips (newest first):"));
    layout->addWidget(clipTable);

    connect(refreshButton, &QPushButton::clicked, this, &ArchiveTab::refresh);
    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &ArchiveTab::refresh);
    timer->start(2000);
    refresh();
}

// Read index.txt: "event camera start_ms frames emergency filename" per line.
void ArchiveTab::refresh()
{
    clipTable->setRowCount(0);
    QFile index(B20_CLIP_INDEX);
    if (index.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&index);
        while (!in.atEnd()) {
            QStringList parts = in.readLine().split(' ');
            if (parts.size() != 6)
                continue;
            clipTable->insertRow(0);                        // newest first
            clipTable->setItem(0, 0, new QTableWidgetItem(parts[0]));
            clipTable->setItem(0, 1, new QTableWidgetItem(parts[1]));
            clipTable->setItem(0, 2, new QTableWidgetItem(parts[3]));
            clipTable->setItem(0, 3, new QTableWidgetItem(parts[4] == "1" ? "yes" : "no"));
            clipTable->setItem(0, 4, new QTableWidgetItem(parts[5]));
        }
    }

    // Storage usage: add up the sizes of all files in the clips folder.
    qint64 total = 0;
    QDir dir(B20_CLIPS_DIR);
    for (const QFileInfo &file : dir.entryInfoList(QDir::Files))
        total += file.size();
    usageLabel->setText(QString("Storage used: %1 KB in %2 clips (folder %3)")
                            .arg(total / 1024)
                            .arg(clipTable->rowCount())
                            .arg(B20_CLIPS_DIR));
}
