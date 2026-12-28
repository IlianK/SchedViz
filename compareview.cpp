#include "compareview.h"
#include "gantt.h"
#include "palette.h"

#include <QPainter>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kFrameMs = 16;

QString number(double v, Metric m)
{
    return m == Metric::LongestWait ? QString::number(qRound(v)) : QString::number(v, 'f', 2);
}
}

CompareView::CompareView(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(420, 320);
    timer = new QTimer(this);
    timer->setTimerType(Qt::PreciseTimer);
    timer->setInterval(kFrameMs);
    connect(timer, &QTimer::timeout, this, &CompareView::onTick);
}

void CompareView::setProcesses(const QVector<Process> &list)
{
    procs = list;
    rebuild();
}

void CompareView::setOptions(const Options &options)
{
    opts = options;
    rebuild();
}

void CompareView::setMetric(Metric m)
{
    metric = m;
    if (announced) {
        announced = false;
        rank();
    }
    update();
}

void CompareView::setTicksPerSecond(double tps)
{
    ticksPerSecond = std::max(0.1, tps);
}

void CompareView::rebuild()
{
    setRunning(false);
    lanes.clear();
    end = 0;
    for (const QString &key : Schedulers::keys()) {
        Lane lane;
        lane.key = key;
        lane.steps = Schedulers::create(key, opts)->run(procs);
        end = std::max(end, lane.steps.last().state.time);
        lanes << lane;
    }
    restart();
}

void CompareView::restart()
{
    setRunning(false);
    clock = 0;
    announced = false;
    for (Lane &lane : lanes) {
        lane.shown = 0;
        lane.rank = 0;
    }
    advanceTo(0);
}

double CompareView::value(const Lane &lane) const
{
    return lane.steps[lane.shown].state.measure(metric, procs);
}

// Each lane shows the last step at or before the clock
void CompareView::advanceTo(double ticks)
{
    clock = std::min(ticks, double(end));
    const int now = int(std::floor(clock + 1e-9));
    for (Lane &lane : lanes) {
        while (lane.shown + 1 < lane.steps.size() && lane.steps[lane.shown + 1].state.time <= now) ++lane.shown;
        if (clock >= end) lane.shown = int(lane.steps.size()) - 1;
    }
    if (isFinished() && !announced && !lanes.isEmpty()) {
        announced = true;
        setRunning(false);
        rank();
    }
    update();
}

void CompareView::rank()
{
    QVector<int> order(lanes.size());
    for (int i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [this](int a, int b) { return value(lanes[a]) < value(lanes[b]) - 1e-9; });
    for (int i = 0; i < order.size(); ++i) {
        const bool tie = i > 0 && std::abs(value(lanes[order[i]]) - value(lanes[order[i - 1]])) < 1e-9;
        lanes[order[i]].rank = i == 0 ? 1 : tie ? lanes[order[i - 1]].rank : lanes[order[i - 1]].rank + 1;
    }
    QStringList best;
    for (int i : order)
        if (lanes[i].rank == 1) best << Schedulers::displayName(lanes[i].key);
    const Lane &worst = lanes[order.last()];
    QString text = QString("%1 %2: %3").arg(best.size() > 1 ? best.mid(0, best.size() - 1).join(", ") + " and " + best.last() : best.first(),
                                  best.size() > 1 ? "tie" : "wins", QString("%1 %2").arg(metricName(metric), number(value(lanes[order.first()]), metric)));
    if (worst.rank > 1) text += QString("; %1 is last with %2").arg(Schedulers::displayName(worst.key), number(value(worst), metric));
    emit raceFinished(text);
}

void CompareView::play()
{
    if (isFinished()) restart();
    setRunning(true);
}

void CompareView::pause()
{
    setRunning(false);
}

void CompareView::stepOnce()
{
    setRunning(false);
    if (isFinished()) {
        restart();
        return;
    }
    advanceTo(std::floor(clock + 1e-9) + 1);
}

void CompareView::setRunning(bool on)
{
    if (on == running) return;
    running = on;
    if (on) {
        frameClock.start();
        timer->start();
    } else {
        timer->stop();
    }
    emit runningChanged(on);
}

void CompareView::onTick()
{
    if (running) advanceTo(clock + ticksPerSecond * std::min<qint64>(frameClock.restart(), 100) / 1000.0);
}

// --- Painting --------------------------------------------------------------

void CompareView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Palette::kBackground);
    p.setRenderHint(QPainter::Antialiasing);
    if (lanes.isEmpty()) return;
    // Lanes in three columns, the chart on the right
    const double gap = 12;
    const double chartW = std::clamp(width() * 0.24, 200.0, 300.0);
    const double lanesW = width() - chartW - gap;
    const int columns = 3, rows = (int(lanes.size()) + columns - 1) / columns;
    const double w = (lanesW - (columns - 1) * gap) / columns, h = (height() - (rows - 1) * gap) / rows;
    for (int i = 0; i < lanes.size(); ++i) paintLane(p, QRectF((i % columns) * (w + gap), (i / columns) * (h + gap), w, h), i);
    paintChart(p, QRectF(lanesW + gap, 0, chartW, height()));
}

void CompareView::paintLane(QPainter &p, const QRectF &r, int index)
{
    const Lane &lane = lanes[index];
    const State &s = lane.steps[lane.shown].state;
    p.setPen(Qt::NoPen);
    p.setBrush(Palette::kPanel);
    p.drawRoundedRect(r, 8, 8);
    const QRectF in = r.adjusted(10, 8, -10, -8);

    QFont f = font();
    f.setPixelSize(13);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Palette::lane(index));
    p.drawText(QRectF(in.left(), in.top(), in.width() - 60, 20), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f).elidedText(Schedulers::displayName(lane.key), Qt::ElideRight, int(in.width() - 60)));
    if (lane.rank > 0) {
        const QString badge = QString("#%1").arg(lane.rank);
        QFont bf = f;
        bf.setPixelSize(12);
        const double bw = QFontMetrics(bf).horizontalAdvance(badge) + 16;
        const QRectF b(in.right() - bw, in.top(), bw, 20);
        p.setPen(Qt::NoPen);
        p.setBrush(lane.rank == 1 ? QColor(46, 160, 90) : QColor(76, 80, 96));
        p.drawRoundedRect(b, 7, 7);
        p.setFont(bf);
        p.setPen(Palette::kText);
        p.drawText(b, Qt::AlignCenter, badge);
    }

    f.setPixelSize(11);
    f.setBold(false);
    p.setFont(f);
    p.setPen(Palette::kDim);
    const QString line = QString("wait %1 · turnaround %2 · response %3")
                             .arg(s.measure(Metric::Waiting, procs), 0, 'f', 1)
                             .arg(s.measure(Metric::Turnaround, procs), 0, 'f', 1)
                             .arg(s.measure(Metric::Response, procs), 0, 'f', 1);
    p.drawText(QRectF(in.left(), in.top() + 21, in.width(), 16), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f).elidedText(line, Qt::ElideRight, int(in.width())));

    int total = end;
    for (const Process &pr : procs) total = std::max(total, pr.arrival + 1);
    Gantt gantt;
    gantt.arrange(QRectF(in.left(), in.top() + 42, in.width(), in.height() - 42), int(procs.size()), total, false, false, 18);
    gantt.paint(p, procs, s, font());
}

void CompareView::paintChart(QPainter &p, const QRectF &r)
{
    p.setPen(Qt::NoPen);
    p.setBrush(Palette::kPanel);
    p.drawRoundedRect(r, 8, 8);
    const QRectF in = r.adjusted(12, 10, -12, -12);
    QFont f = font();
    f.setPixelSize(13);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Palette::kText);
    QString title = metricName(metric);
    title[0] = title[0].toUpper();
    p.drawText(QRectF(in.left(), in.top(), in.width(), 20), Qt::AlignLeft | Qt::AlignVCenter, title);
    f.setPixelSize(11);
    f.setBold(false);
    p.setFont(f);
    p.setPen(Palette::kQuiet);
    p.drawText(QRectF(in.left(), in.top() + 20, in.width(), 16), Qt::AlignLeft | Qt::AlignVCenter,
               isFinished() ? QString("lower is better") : QString("so far, at t = %1").arg(int(clock)));

    double most = 1;
    for (const Lane &lane : lanes) most = std::max(most, lane.steps.last().state.measure(metric, procs));

    const double top = in.top() + 48;
    const double rowH = std::min(54.0, (in.bottom() - top) / lanes.size());
    for (int i = 0; i < lanes.size(); ++i) {
        const double y = top + i * rowH;
        p.setPen(Palette::kDim);
        p.drawText(QRectF(in.left(), y, in.width(), 16), Qt::AlignLeft | Qt::AlignVCenter, Schedulers::displayName(lanes[i].key));
        const double v = value(lanes[i]);
        const QRectF track(in.left(), y + 18, in.width() - 44, std::min(16.0, rowH - 24));
        p.setPen(Qt::NoPen);
        p.setBrush(Palette::kEmpty);
        p.drawRoundedRect(track, 3, 3);
        p.setBrush(Palette::lane(i));
        p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * v / most, track.height()), 3, 3);
        p.setPen(lanes[i].rank == 1 ? Palette::kFound : Palette::kText);
        p.drawText(QRectF(track.right() + 6, track.top() - 2, 40, track.height() + 4), Qt::AlignLeft | Qt::AlignVCenter, number(v, metric));
    }
}
