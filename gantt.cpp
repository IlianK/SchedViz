#include "gantt.h"
#include "palette.h"

#include <QPainter>
#include <algorithm>
#include <cmath>

void hatch(QPainter &p, const QRectF &r, const QColor &color, double step)
{
    p.save();
    p.setClipRect(r);
    p.setPen(QPen(color, 1));
    for (double d = -r.height(); d < r.width(); d += step)
        p.drawLine(QPointF(r.left() + d, r.bottom()), QPointF(r.left() + d + r.height(), r.top()));
    p.restore();
}

void Gantt::arrange(const QRectF &a, int processes, int totalTime, bool labels, bool numbers, double maxRow)
{
    area = a;
    n = processes;
    total = std::max(1, totalTime);
    showNumbers = numbers;
    labelW = labels ? 40 : 18;
    numbersW = numbers ? 78 : 0;
    const double axisH = 16, cpuGap = 8;
    rowH = std::clamp((a.height() - axisH - cpuGap) / (n + 1), 6.0, maxRow);
    chart = QRectF(a.left() + labelW, a.top(), a.width() - labelW - numbersW, rowH * (n + 1) + cpuGap);
}

QRectF Gantt::row(int i) const
{
    const double y = chart.top() + i * rowH + (i > 0 ? 8 : 0);
    return QRectF(chart.left(), y, chart.width(), rowH);
}

double Gantt::x(double time) const
{
    return chart.left() + chart.width() * time / total;
}

int Gantt::timeAt(double px) const
{
    return std::clamp(int(std::round((px - chart.left()) / chart.width() * total)), 0, total);
}

void Gantt::paint(QPainter &p, const QVector<Process> &list, const State &s, const QFont &base) const
{
    p.save();
    const double tick = chart.width() / total;
    const double pad = std::max(1.0, rowH * 0.12);

    // Grid: a line per tick when there is room, a stronger one every 5
    const int every = tick >= 9 ? 5 : tick >= 4 ? 10 : 20;
    for (int t = 0; t <= total; ++t) {
        const bool major = t % every == 0;
        if (!major && tick < 7) continue;
        p.setPen(QPen(QColor(255, 255, 255, major ? 26 : 10), 1));
        p.drawLine(QPointF(x(t), chart.top()), QPointF(x(t), chart.bottom()));
    }
    QFont f = base;
    f.setPixelSize(10);
    p.setFont(f);
    p.setPen(Palette::kQuiet);
    for (int t = 0; t <= total; t += every)
        p.drawText(QRectF(x(t) - 20, chart.bottom() + 2, 40, 13), Qt::AlignCenter, QString::number(t));

    // Labels
    f.setPixelSize(int(std::clamp(rowH * 0.5, 9.0, 12.0)));
    f.setBold(true);
    p.setFont(f);
    const QRectF cpuRow = row(0);
    p.setPen(Palette::kDim);
    if (labelW > 30) p.drawText(QRectF(area.left(), cpuRow.top(), labelW - 6, rowH), Qt::AlignRight | Qt::AlignVCenter, "CPU");
    for (int i = 0; i < n; ++i) {
        p.setPen(Palette::process(i).lighter(125));
        p.drawText(QRectF(area.left(), row(i + 1).top(), labelW - 6, rowH), Qt::AlignRight | Qt::AlignVCenter, list[i].name);
    }

    // The CPU row: who ran when
    p.setPen(Qt::NoPen);
    p.setBrush(Palette::kEmpty);
    p.drawRect(cpuRow.adjusted(0, pad, 0, -pad));
    for (const Slice &sl : s.cpu) {
        const QRectF r(x(sl.start), cpuRow.top() + pad, x(sl.end) - x(sl.start), rowH - 2 * pad);
        if (sl.process == kSwitch) {
            p.setBrush(Palette::mix(Palette::kSwitch, Palette::kBackground, 0.6));
            p.drawRect(r);
            hatch(p, r, Palette::kSwitch, 4);
            continue;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(Palette::process(sl.process));
        p.drawRect(r.adjusted(0, 0, -0.5, 0));
        if (r.width() >= 12 && rowH >= 12) {
            p.setPen(Palette::kText);
            p.drawText(r, Qt::AlignCenter, list[sl.process].name);
            p.setPen(Qt::NoPen);
        }
    }

    // One row per process: waiting as a thin bar, running as a full one
    QFont small = base;
    small.setPixelSize(int(std::clamp(rowH * 0.48, 9.0, 11.0)));
    for (int i = 0; i < n; ++i) {
        const QRectF r = row(i + 1);
        const QColor c = Palette::process(i);
        const ProcessState &ps = s.procs[i];
        const bool arrived = ps.where != Where::Arriving;
        // Arrival marker
        const double ax = x(list[i].arrival);
        QPolygonF tri;
        const double ts = std::min(6.0, rowH * 0.35);
        tri << QPointF(ax, r.bottom() - pad) << QPointF(ax - ts, r.bottom() - pad - ts * 1.3) << QPointF(ax + ts, r.bottom() - pad - ts * 1.3);
        p.setPen(arrived ? Qt::NoPen : QPen(Palette::mix(c, Palette::kBackground, 0.4), 1));
        p.setBrush(arrived ? c.lighter(120) : Qt::NoBrush);
        p.drawPolygon(tri);
        if (arrived) {
            const int end = ps.finish >= 0 ? ps.finish : s.time;
            const double h = std::max(2.0, rowH * 0.22);
            p.setPen(Qt::NoPen);
            p.setBrush(Palette::mix(c, Palette::kBackground, 0.62));
            p.drawRect(QRectF(x(list[i].arrival), r.center().y() - h / 2, x(end) - x(list[i].arrival), h));
        }
        p.setBrush(c);
        for (const Slice &sl : s.cpu)
            if (sl.process == i) p.drawRect(QRectF(x(sl.start), r.top() + pad, x(sl.end) - x(sl.start) - 0.5, rowH - 2 * pad));
        if (ps.finish >= 0) {
            p.setPen(QPen(Palette::kFound, 2));
            p.drawLine(QPointF(x(ps.finish), r.top() + pad), QPointF(x(ps.finish), r.bottom() - pad));
            p.setPen(Qt::NoPen);
        }
        if (showNumbers) {
            p.setFont(small);
            const QRectF numbers(chart.right() + 8, r.top(), numbersW - 8, rowH);
            if (ps.finish >= 0) {
                p.setPen(Palette::kDim);
                p.drawText(numbers, Qt::AlignLeft | Qt::AlignVCenter, QString("waited %1").arg(s.waited(i, list)));
            } else {
                p.setPen(Palette::kQuiet);
                p.drawText(numbers, Qt::AlignLeft | Qt::AlignVCenter, QString("needs %1").arg(list[i].burst));
            }
        }
    }

    // Now
    const double nx = x(s.time);
    p.setPen(QPen(Palette::kText, 1.5));
    p.drawLine(QPointF(nx, chart.top() - 3), QPointF(nx, chart.bottom() + 1));
    p.restore();
}
