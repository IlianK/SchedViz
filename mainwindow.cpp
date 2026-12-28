#include "mainwindow.h"
#include "codedrawer.h"
#include "compareview.h"
#include "gantt.h"
#include "palette.h"
#include "schedview.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QtMath>

namespace {
const char *kSelectedStyle = "background-color: #4e6ef2; color: white; font-weight: bold;";

QPushButton *toolButton(const QString &text, const QString &icon, QWidget *parent)
{
    auto *b = icon.isEmpty() ? new QPushButton(text, parent) : new QPushButton(QIcon(":/icons/icons/" + icon), text, parent);
    b->setIconSize(QSize(25, 25));
    b->setMinimumSize(90, 36);
    b->setMaximumHeight(36);
    return b;
}

QLabel *groupLabel(const QString &text, QWidget *parent)
{
    auto *l = new QLabel(text, parent);
    QFont f = l->font();
    f.setBold(true);
    l->setFont(f);
    l->setAlignment(Qt::AlignCenter);
    return l;
}

// Small samples of what the views draw
enum class Sample { Running, Waiting, Switch, Arrives, Done };
QPixmap swatch(Sample kind)
{
    QPixmap pm(18, 14);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor c = Palette::process(0);
    p.setPen(Qt::NoPen);
    switch (kind) {
    case Sample::Running:
        p.setBrush(c);
        p.drawRect(QRectF(1, 2, 16, 10));
        break;
    case Sample::Waiting:
        p.setBrush(Palette::mix(c, Palette::kBackground, 0.62));
        p.drawRect(QRectF(1, 5.5, 16, 3));
        break;
    case Sample::Switch: {
        const QRectF r(1, 2, 16, 10);
        p.setBrush(Palette::mix(Palette::kSwitch, Palette::kBackground, 0.6));
        p.drawRect(r);
        hatch(p, r, Palette::kSwitch, 4);
        break;
    }
    case Sample::Arrives: {
        QPolygonF tri;
        tri << QPointF(9, 12) << QPointF(3, 4) << QPointF(15, 4);
        p.setBrush(c.lighter(120));
        p.drawPolygon(tri);
        break;
    }
    case Sample::Done:
        p.setPen(QPen(Palette::kFound, 2));
        p.drawLine(QPointF(9, 1), QPointF(9, 13));
        break;
    }
    return pm;
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle("SchedViz");

    auto *central = new QWidget(this);
    auto *columns = new QHBoxLayout(central);
    columns->setContentsMargins(9, 9, 9, 0);
    columns->setSpacing(12);

    auto *host = new QWidget(central);
    auto *hostLayout = new QVBoxLayout(host);
    hostLayout->setContentsMargins(0, 0, 0, 0);
    schedView = new SchedView(host);
    hostLayout->addWidget(schedView);
    codeDrawer = new CodeDrawer(host);
    schedView->setRightInset(codeDrawer->coveredWidth());
    connect(codeDrawer, &CodeDrawer::coveredWidthChanged, schedView, &SchedView::setRightInset);
    connect(schedView, &SchedView::codeChanged, codeDrawer, &CodeDrawer::setCode);
    connect(schedView, &SchedView::codeLineChanged, codeDrawer, &CodeDrawer::setCurrentLine);

    pages = new QStackedWidget(central);
    compareView = new CompareView(pages);
    pages->addWidget(host);
    pages->addWidget(compareView);

    auto *right = new QVBoxLayout;
    right->setSpacing(6);
    right->addWidget(createToolbar());
    right->addWidget(createStatsRow());
    right->addWidget(pages, 1);
    right->addWidget(createLegend(central));
    columns->addWidget(createSidebar());
    columns->addLayout(right, 1);
    setCentralWidget(central);

    connect(schedView, &SchedView::statsChanged, this, [this](const SchedView::Stats &s) {
        timeLabel->setText(QString("Time: %1").arg(s.time));
        waitingLabel->setText(QString("Waiting: %1").arg(s.waiting, 0, 'f', 2));
        turnaroundLabel->setText(QString("Turnaround: %1").arg(s.turnaround, 0, 'f', 2));
        responseLabel->setText(QString("Response: %1").arg(s.response, 0, 'f', 2));
        switchesLabel->setText(QString("Switches: %1").arg(s.switches));
        busyLabel->setText(QString("CPU busy: %1%").arg(qRound(100 * s.busy)));
    });
    connect(schedView, &SchedView::noteChanged, this, [this](const QString &note) {
        if (!comparing) statusBar()->showMessage(note);
    });
    connect(schedView, &SchedView::runningChanged, this, &MainWindow::updateButtons);
    connect(schedView, &SchedView::finished, this, [this](const QString &s) {
        if (!comparing) statusBar()->showMessage(s);
        updateButtons();
    });
    connect(compareView, &CompareView::runningChanged, this, &MainWindow::updateButtons);
    connect(compareView, &CompareView::raceFinished, this, [this](const QString &s) {
        if (comparing) statusBar()->showMessage(s);
    });

    onSpeedChanged(speedSlider->value());
    changeOptions();
    newProcesses();
    statusBar()->showMessage("Press Play to run the scheduler, or Step to go one event at a time");
    resize(1280, 800);
}

// --- Sidebar ---------------------------------------------------------------

QWidget *MainWindow::createSidebar()
{
    auto *content = new QWidget;
    auto *v = new QVBoxLayout(content);
    v->setContentsMargins(0, 0, 4, 0);
    v->setSpacing(5);

    auto *title = new QLabel("SchedViz", content);
    QFont f = title->font();
    f.setPointSize(15);
    f.setBold(true);
    title->setFont(f);
    title->setAlignment(Qt::AlignCenter);
    v->addWidget(title);

    v->addWidget(groupLabel("Schedulers", content));
    for (const QString &key : Schedulers::keys()) {
        auto *b = new QPushButton(Schedulers::displayName(key), content);
        b->setToolTip(Schedulers::about(key));
        schedulerButtons.insert(b, key);
        connect(b, &QPushButton::clicked, this, [this, b] { selectScheduler(b); });
        v->addWidget(b);
        if (key == schedView->schedulerKey()) {
            b->setStyleSheet(kSelectedStyle);
            selectedButton = b;
        }
    }

    v->addWidget(groupLabel("Compare", content));
    compareButton = new QPushButton("Compare all", content);
    compareButton->setCheckable(true);
    compareButton->setStyleSheet(QString("QPushButton:checked { %1 }").arg(kSelectedStyle));
    compareButton->setToolTip("Every scheduler at once, on the same processes, ranked at the end");
    connect(compareButton, &QPushButton::toggled, this, &MainWindow::setCompare);
    v->addWidget(compareButton);

    v->addSpacing(6);
    auto *settings = new QWidget(content);
    auto *grid = new QGridLayout(settings);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setVerticalSpacing(5);
    grid->addWidget(groupLabel("Settings", settings), 0, 0, 1, 2);
    quantumCombo = new QComboBox(settings);
    for (int q : {1, 2, 3, 4, 5, 8}) quantumCombo->addItem(q == 1 ? QString("1 tick") : QString("%1 ticks").arg(q), q);
    quantumCombo->setCurrentIndex(2);
    quantumCombo->setToolTip("How long a process may run before the next one gets a turn:\n"
                             "in Round Robin, and in the top queue of Multilevel Feedback (twice as long one queue down)");
    quantumCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    switchCombo = new QComboBox(settings);
    switchCombo->addItem("Free", 0);
    switchCombo->addItem("1 tick", 1);
    switchCombo->addItem("2 ticks", 2);
    switchCombo->setToolTip("Time lost whenever the CPU switches to another process:\n"
                            "saving one process's registers and loading the next one's");
    switchCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    grid->addWidget(new QLabel("Quantum", settings), 1, 0);
    grid->addWidget(quantumCombo, 1, 1);
    grid->addWidget(new QLabel("Switch", settings), 2, 0);
    grid->addWidget(switchCombo, 2, 1);
    grid->setColumnStretch(1, 1);
    v->addWidget(settings);
    for (QComboBox *c : {quantumCombo, switchCombo})
        connect(c, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::changeOptions);

    v->addSpacing(6);
    auto *add = new QWidget(content);
    auto *ag = new QGridLayout(add);
    ag->setContentsMargins(0, 0, 0, 0);
    ag->setVerticalSpacing(5);
    ag->addWidget(groupLabel("Add a process", add), 0, 0, 1, 2);
    arrivalSpin = new QSpinBox(add);
    arrivalSpin->setRange(0, Workloads::kMaxArrival);
    arrivalSpin->setToolTip("The tick it arrives at");
    burstSpin = new QSpinBox(add);
    burstSpin->setRange(1, Workloads::kMaxBurst);
    burstSpin->setValue(4);
    burstSpin->setToolTip("How many ticks of CPU it needs");
    prioritySpin = new QSpinBox(add);
    prioritySpin->setRange(1, 5);
    prioritySpin->setValue(3);
    prioritySpin->setToolTip("How important it is: 1 is the most important");
    const QStringList names = {"Arrives", "Needs", "Priority"};
    const QVector<QSpinBox *> spins = {arrivalSpin, burstSpin, prioritySpin};
    for (int i = 0; i < spins.size(); ++i) {
        ag->addWidget(new QLabel(names[i], add), i + 1, 0);
        spins[i]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        ag->addWidget(spins[i], i + 1, 1);
    }
    addButton = new QPushButton("Add", add);
    addButton->setToolTip("Add a process with these values");
    removeButton = new QPushButton("Remove last", add);
    removeButton->setToolTip("Remove the process that was added last");
    connect(addButton, &QPushButton::clicked, this, &MainWindow::addProcess);
    connect(removeButton, &QPushButton::clicked, this, &MainWindow::removeProcess);
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(5);
    for (QPushButton *b : {addButton, removeButton}) {
        b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        buttons->addWidget(b);
    }
    ag->addLayout(buttons, spins.size() + 1, 0, 1, 2);
    ag->setColumnStretch(1, 1);
    v->addWidget(add);
    v->addStretch();

    auto *scroll = new QScrollArea(this);
    scroll->setWidget(content);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFixedWidth(196);
    return scroll;
}

QWidget *MainWindow::createLegend(QWidget *parent)
{
    auto *box = new QWidget(parent);
    auto *row = new QHBoxLayout(box);
    row->setContentsMargins(0, 2, 0, 4);
    row->setSpacing(5);
    auto item = [row, box](const QPixmap &icon, const QString &text, const QString &tip) {
        auto *l = new QLabel(box);
        l->setPixmap(icon);
        auto *t = new QLabel(text, box);
        l->setToolTip(tip);
        t->setToolTip(tip);
        row->addWidget(l);
        row->addWidget(t);
        row->addSpacing(10);
    };
    item(swatch(Sample::Arrives), "Arrives", "When the process arrives; an outline until then");
    item(swatch(Sample::Waiting), "Waiting", "Ready, but another process has the CPU");
    item(swatch(Sample::Running), "Running", "The process has the CPU");
    item(swatch(Sample::Switch), "Context switch", "The CPU switches to another process and does no work");
    item(swatch(Sample::Done), "Done", "The process has finished");
    row->addStretch();
    return box;
}

// --- Toolbar and stats -----------------------------------------------------

QWidget *MainWindow::createToolbar()
{
    auto *row = new QWidget(this);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);

    workloadCombo = new QComboBox(row);
    for (const QString &w : Workloads::keys()) {
        workloadCombo->addItem(Workloads::displayName(w), w);
        workloadCombo->setItemData(workloadCombo->count() - 1, Workloads::about(w), Qt::ToolTipRole);
    }
    workloadCombo->setMinimumHeight(36);
    workloadCombo->setMinimumWidth(150);
    workloadCombo->setToolTip("The kind of processes New makes. Each shows where some scheduler goes wrong");
    connect(workloadCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::newProcesses);

    countCombo = new QComboBox(row);
    for (int n : {3, 4, 5, 6, 8, 10}) countCombo->addItem(QString("%1 processes").arg(n), n);
    countCombo->setCurrentIndex(2);
    countCombo->setMinimumHeight(36);
    countCombo->setToolTip("How many processes New makes");
    connect(countCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MainWindow::newProcesses);

    auto *newButton = toolButton("New", "shuffle-svgrepo-com.svg", row);
    newButton->setToolTip("New processes of the chosen kind");
    connect(newButton, &QPushButton::clicked, this, &MainWindow::newProcesses);

    auto *restart = toolButton("Restart", "restart-svgrepo-com.svg", row);
    restart->setToolTip("Back to the start");
    playButton = toolButton("Play", "play-svgrepo-com.svg", row);
    playButton->setToolTip("Run the scheduler; once it has finished, run it again");
    pauseButton = toolButton("Pause", "pause-svgrepo-com.svg", row);
    auto *step = toolButton("Step", "rewind-forward-svgrepo-com.svg", row);
    step->setToolTip("The next event: an arrival, a switch, or one tick of work");
    endButton = toolButton("To the end", "", row);
    endButton->setToolTip("Run to the end at once. Click or drag on the timeline to go back");

    connect(restart, &QPushButton::clicked, this, [this] {
        if (comparing) {
            compareView->restart();
            statusBar()->showMessage("Back at the start: press Play");
        } else {
            schedView->restart();
        }
        updateButtons();
    });
    connect(playButton, &QPushButton::clicked, this, [this] {
        if (comparing) {
            compareView->play();
            statusBar()->showMessage("Every scheduler on the same processes, tick by tick");
        } else {
            schedView->play();
        }
    });
    connect(pauseButton, &QPushButton::clicked, this, [this] { comparing ? compareView->pause() : schedView->pause(); });
    connect(step, &QPushButton::clicked, this, [this] {
        if (comparing) {
            compareView->stepOnce();
            if (!compareView->isFinished()) statusBar()->showMessage("One tick for every scheduler (press Play to continue)");
        } else {
            schedView->stepOnce();
        }
        updateButtons();
    });
    connect(endButton, &QPushButton::clicked, this, [this] {
        schedView->finishNow();
        updateButtons();
    });

    h->addWidget(workloadCombo);
    h->addWidget(countCombo);
    h->addWidget(newButton);
    for (QPushButton *b : {restart, playButton, pauseButton, step, endButton}) h->addWidget(b);
    h->addStretch();
    return row;
}

QWidget *MainWindow::createStatsRow()
{
    auto *row = new QWidget(this);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(10);
    h->addWidget(new QLabel("Speed", row));
    speedSlider = new QSlider(Qt::Horizontal, row);
    speedSlider->setRange(0, 100);
    speedSlider->setValue(35);
    speedSlider->setFixedWidth(140);
    connect(speedSlider, &QSlider::valueChanged, this, &MainWindow::onSpeedChanged);
    h->addWidget(speedSlider);
    h->addSpacing(12);

    singleStats = new QWidget(row);
    auto *stats = new QHBoxLayout(singleStats);
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(10);
    timeLabel = new QLabel(singleStats);
    waitingLabel = new QLabel(singleStats);
    waitingLabel->setToolTip("Ticks spent ready but not running, on average over all processes (so far)");
    turnaroundLabel = new QLabel(singleStats);
    turnaroundLabel->setToolTip("Ticks from arriving to being done, on average (so far)");
    responseLabel = new QLabel(singleStats);
    responseLabel->setToolTip("Ticks from arriving to running for the first time, on average (so far)");
    switchesLabel = new QLabel(singleStats);
    switchesLabel->setToolTip("How often the CPU went from one process to another");
    busyLabel = new QLabel(singleStats);
    busyLabel->setToolTip("The share of ticks so far in which a process ran");
    for (QLabel *l : {timeLabel, waitingLabel, turnaroundLabel, responseLabel, switchesLabel, busyLabel}) {
        stats->addWidget(l);
        stats->addSpacing(4);
    }
    h->addWidget(singleStats);

    compareOptions = new QWidget(row);
    auto *pick = new QHBoxLayout(compareOptions);
    pick->setContentsMargins(0, 0, 0, 0);
    pick->setSpacing(8);
    auto *metric = new QComboBox(compareOptions);
    metric->addItem("Average waiting", int(Metric::Waiting));
    metric->addItem("Average turnaround", int(Metric::Turnaround));
    metric->addItem("Average response", int(Metric::Response));
    metric->addItem("Longest wait", int(Metric::LongestWait));
    metric->setToolTip("What decides the ranking, lower is better. Longest wait shows\n"
                       "whether one process is left behind. Changing it re-ranks a finished race");
    connect(metric, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this, metric] { compareView->setMetric(Metric(metric->currentData().toInt())); });
    pick->addWidget(new QLabel("Winner by", compareOptions));
    pick->addWidget(metric);
    compareOptions->hide();
    h->addWidget(compareOptions);
    h->addStretch();
    return row;
}

// --- Actions ---------------------------------------------------------------

void MainWindow::selectScheduler(QPushButton *button)
{
    if (selectedButton) selectedButton->setStyleSheet("");
    button->setStyleSheet(kSelectedStyle);
    selectedButton = button;
    schedView->setScheduler(schedulerButtons.value(button));
    if (comparing) compareButton->setChecked(false);
    updateButtons();
    statusBar()->showMessage(QString("%1: %2").arg(button->text(), Schedulers::about(schedulerButtons.value(button))));
}

void MainWindow::newProcesses()
{
    const QString w = workloadCombo->currentData().toString();
    setProcesses(Workloads::make(w, countCombo->currentData().toInt(), QRandomGenerator::global()->generate()));
    statusBar()->showMessage(QString("%1: %2").arg(Workloads::displayName(w), Workloads::about(w)));
}

void MainWindow::setProcesses(const QVector<Process> &list)
{
    schedView->setProcesses(list);
    compareView->setProcesses(list);
    addButton->setEnabled(list.size() < Workloads::kMaxProcesses);
    removeButton->setEnabled(list.size() > 1);
    updateButtons();
}

void MainWindow::addProcess()
{
    QVector<Process> list = schedView->processes();
    if (list.size() >= Workloads::kMaxProcesses) return;
    Process p{Workloads::nameFor(int(list.size())), arrivalSpin->value(), burstSpin->value(), prioritySpin->value()};
    list << p;
    setProcesses(list);
    statusBar()->showMessage(QString("Added %1: arrives at %2, needs %3 ticks, priority %4").arg(p.name).arg(p.arrival).arg(p.burst).arg(p.priority));
}

void MainWindow::removeProcess()
{
    QVector<Process> list = schedView->processes();
    if (list.size() <= 1) return;
    const QString name = list.last().name;
    list.removeLast();
    setProcesses(list);
    statusBar()->showMessage(QString("Removed %1").arg(name));
}

void MainWindow::changeOptions()
{
    const Options o{quantumCombo->currentData().toInt(), switchCombo->currentData().toInt()};
    schedView->setOptions(o);
    compareView->setOptions(o);
    updateButtons();
}

// 0.5 to 60 events per second, exponential so both ends are usable; Compare all goes by ticks
void MainWindow::onSpeedChanged(int value)
{
    const double sps = 0.5 * qPow(120.0, value / 100.0);
    schedView->setStepsPerSecond(sps);
    compareView->setTicksPerSecond(sps);
    speedSlider->setToolTip(QString("Speed: %1 events/s (Compare all: ticks/s)").arg(sps, 0, 'f', sps < 10 ? 1 : 0));
}

void MainWindow::updateButtons()
{
    const bool running = comparing ? compareView->isRunning() : schedView->isRunning();
    playButton->setEnabled(!running);
    pauseButton->setEnabled(running);
    endButton->setEnabled(!comparing && !schedView->isFinished());
}

void MainWindow::setCompare(bool on)
{
    schedView->pause();
    compareView->pause();
    comparing = on;
    pages->setCurrentIndex(on ? 1 : 0);
    singleStats->setVisible(!on);
    compareOptions->setVisible(on);
    updateButtons();
    statusBar()->showMessage(on ? QString("Compare all: every scheduler on the same processes. Press Play")
                                : QString("Press Play or Step to run %1").arg(Schedulers::displayName(schedView->schedulerKey())));
}
