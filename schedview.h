#pragma once
#include "gantt.h"
#include "sched/scheduler.h"

#include <QElapsedTimer>
#include <QHash>
#include <QWidget>
#include <memory>

class QTimer;

// One scheduler running a set of processes, event by event
class SchedView : public QWidget
{
    Q_OBJECT
public:
    struct Stats {
        int time = 0;
        int done = 0, count = 0;
        double waiting = 0, turnaround = 0, response = 0;
        int switches = 0;
        double busy = 0;   // share of the ticks so far the CPU ran a process
    };

    explicit SchedView(QWidget *parent = nullptr);
    ~SchedView() override;

    void setScheduler(const QString &key);
    void setOptions(const Options &options);
    void setProcesses(const QVector<Process> &list);
    const QVector<Process> &processes() const { return procs; }
    QString schedulerKey() const { return key; }

    void play();
    void pause();
    void stepOnce();
    void restart();
    void finishNow();
    void jumpToTime(int time);
    bool isRunning() const { return running; }
    bool isFinished() const { return shown >= int(steps.size()) - 1; }
    void setStepsPerSecond(double sps);
    void setRightInset(int px);

    Stats stats() const;
    QString summary() const;

signals:
    void codeChanged(const QString &title, const QStringList &lines);
    void codeLineChanged(int line);
    void statsChanged(const SchedView::Stats &stats);
    void noteChanged(const QString &note);
    void runningChanged(bool running);
    void finished(const QString &summary);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    QString key = "FCFS";
    Options opts;
    QVector<Process> procs;
    std::unique_ptr<Scheduler> scheduler;
    QVector<Step> steps;
    int shown = 0;

    bool running = false;
    double stepsPerSecond = 3;
    double stepBudget = 0;
    double progress = 1.0;
    QTimer *timer = nullptr;
    QElapsedTimer frameClock, transitionClock;
    int rightInset = 0;

    using Scene = QHash<int, QRectF>;   // process -> chip
    Scene from;

    struct Geometry {
        QRectF panel, machine, gantt;
        QRectF arriving, queues, cpu, cpuBox, done;
        double chipH = 28;
    };
    Geometry geometry() const;
    Scene scene(const Geometry &g, const Step &step) const;
    Scene drawnScene() const;
    QRectF queueRow(const Geometry &g, int level) const;

    const Step &current() const { return steps[shown]; }
    void rebuild(bool keepTime);
    void show(int index, bool animate);
    void setRunning(bool on);
    void onTick();
    int transitionMs() const;
    void emitState();
    int indexAtTime(int time) const;
    void jumpToX(double x);

    void paintPanel(QPainter &p, const Geometry &g);
    void paintMachine(QPainter &p, const Geometry &g);
    void paintChip(QPainter &p, const QRectF &r, int process, const Step &step) const;
};
