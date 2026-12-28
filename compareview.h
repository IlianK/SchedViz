#pragma once
#include "sched/scheduler.h"

#include <QElapsedTimer>
#include <QWidget>

class QTimer;

// Every scheduler on the same processes, tick by tick, ranked at the end
class CompareView : public QWidget
{
    Q_OBJECT
public:
    explicit CompareView(QWidget *parent = nullptr);

    void setProcesses(const QVector<Process> &list);
    void setOptions(const Options &options);
    void setMetric(Metric m);
    void setTicksPerSecond(double tps);

    void play();
    void pause();
    void stepOnce();
    void restart();
    bool isRunning() const { return running; }
    bool isFinished() const { return clock >= end; }

signals:
    void runningChanged(bool running);
    void raceFinished(const QString &summary);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct Lane {
        QString key;
        QVector<Step> steps;
        int shown = 0;
        int rank = 0;
    };

    QVector<Process> procs;
    Options opts;
    Metric metric = Metric::Waiting;
    QVector<Lane> lanes;
    double clock = 0;
    int end = 0;
    double ticksPerSecond = 4;
    bool running = false;
    bool announced = false;
    QTimer *timer = nullptr;
    QElapsedTimer frameClock;

    void rebuild();
    void advanceTo(double ticks);
    void setRunning(bool on);
    void onTick();
    void rank();
    double value(const Lane &lane) const;

    void paintLane(QPainter &p, const QRectF &r, int index);
    void paintChart(QPainter &p, const QRectF &r);
};
