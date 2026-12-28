#pragma once
#include "sched/scheduler.h"

#include <QHash>
#include <QMainWindow>

class CodeDrawer;
class CompareView;
class SchedView;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    SchedView *schedView = nullptr;
    CompareView *compareView = nullptr;
    CodeDrawer *codeDrawer = nullptr;
    QStackedWidget *pages = nullptr;
    bool comparing = false;

    QComboBox *workloadCombo = nullptr;
    QComboBox *countCombo = nullptr;
    QComboBox *quantumCombo = nullptr;
    QComboBox *switchCombo = nullptr;
    QSpinBox *arrivalSpin = nullptr;
    QSpinBox *burstSpin = nullptr;
    QSpinBox *prioritySpin = nullptr;
    QPushButton *addButton = nullptr;
    QPushButton *removeButton = nullptr;
    QPushButton *compareButton = nullptr;
    QPushButton *playButton = nullptr;
    QPushButton *pauseButton = nullptr;
    QPushButton *endButton = nullptr;
    QSlider *speedSlider = nullptr;
    QLabel *timeLabel = nullptr;
    QLabel *waitingLabel = nullptr;
    QLabel *turnaroundLabel = nullptr;
    QLabel *responseLabel = nullptr;
    QLabel *switchesLabel = nullptr;
    QLabel *busyLabel = nullptr;
    QWidget *singleStats = nullptr;
    QWidget *compareOptions = nullptr;

    QHash<QPushButton *, QString> schedulerButtons;
    QPushButton *selectedButton = nullptr;

    QWidget *createSidebar();
    QWidget *createToolbar();
    QWidget *createStatsRow();
    QWidget *createLegend(QWidget *parent);
    void selectScheduler(QPushButton *button);
    void newProcesses();
    void setProcesses(const QVector<Process> &list);
    void changeOptions();
    void addProcess();
    void removeProcess();
    void setCompare(bool on);
    void updateButtons();
    void onSpeedChanged(int value);
};
