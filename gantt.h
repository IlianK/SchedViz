#pragma once
#include "sched/scheduler.h"

#include <QColor>
#include <QFont>
#include <QRectF>

class QPainter;

// The timeline: a row for the CPU, then one per process
class Gantt
{
public:
    void arrange(const QRectF &area, int processes, int totalTime, bool labels, bool numbers, double maxRow = 24);
    void paint(QPainter &p, const QVector<Process> &list, const State &s, const QFont &font) const;

    double x(double time) const;
    int timeAt(double x) const;
    QRectF bounds() const { return area; }
    QRectF plot() const { return chart; }

private:
    QRectF area, chart;
    int n = 0;
    int total = 1;
    double rowH = 20;
    double labelW = 0, numbersW = 0;
    bool showNumbers = true;

    QRectF row(int i) const;   // 0 = CPU, i + 1 = process i
};

void hatch(QPainter &p, const QRectF &r, const QColor &color, double step = 5);
