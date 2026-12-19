#ifndef ARCHIVETAB_H
#define ARCHIVETAB_H

#include <QLabel>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

// Archive tab (Member 1): lists the saved clips from index.txt and shows
// how much storage the clips folder uses. Refreshes every 2 seconds.
class ArchiveTab : public QWidget
{
    Q_OBJECT

public:
    explicit ArchiveTab(QWidget *parent = nullptr);

private:
    void refresh();

    QTableWidget *clipTable;
    QLabel *usageLabel;
    QTimer *timer;
};

#endif // ARCHIVETAB_H
