#include "schedview.h"
#include "palette.h"

#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kFrameMs = 16;
constexpr double kGanttRow = 30;   // the tallest a timeline row gets

double ease(double t)
{
    return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
}

QRectF lerp(const QRectF &a, const QRectF &b, double t)
{
    return QRectF(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t, a.width() + (b.width() - a.width()) * t,
                  a.height() + (b.height() - a.height()) * t);
}

QColor ringFor(Event e)
{
    switch (e) {
    case Event::Arrive: return Palette::kFocus;
    case Event::Dispatch: return Palette::kPath;
    case Event::Preempt:
    case Event::Expire: return Palette::kWarn;
    case Event::Finish: return Palette::kFound;
    default: return QColor();
    }
}
}

SchedView::SchedView(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(420, 320);
    timer = new QTimer(this);
    timer->setTimerType(Qt::PreciseTimer);
    timer->setInterval(kFrameMs);
    connect(timer, &QTimer::timeout, this, &SchedView::onTick);
    procs = Workloads::make("Mixed", 5, 1);
    rebuild(false);
}

SchedView::~SchedView() = default;

// --- Model -----------------------------------------------------------------

void SchedView::setScheduler(const QString &k)
{
    key = k;
    rebuild(true);
}

void SchedView::setOptions(const Options &o)
{
    opts = o;
    rebuild(true);
}

void SchedView::setProcesses(const QVector<Process> &list)
{
    procs = list;
    rebuild(false);
}

void SchedView::rebuild(bool keepTime)
{
    setRunning(false);
    const int time = keepTime && !steps.isEmpty() && shown > 0 ? current().state.time : -1;
    scheduler = Schedulers::create(key, opts);
    steps = scheduler->run(procs);
    shown = time < 0 ? 0 : indexAtTime(time);
    from = Scene();
    progress = 1.0;
    emit codeChanged(Schedulers::displayName(key), scheduler->pseudocode());
    emitState();
    update();
}

int SchedView::indexAtTime(int time) const
{
    int index = 0;
    for (int i = 0; i < steps.size(); ++i)
        if (steps[i].state.time <= time) index = i;
    return index;
}

SchedView::Stats SchedView::stats() const
{
    Stats st;
    const State &s = current().state;
    st.time = s.time;
    st.count = int(procs.size());
    for (const ProcessState &ps : s.procs) st.done += ps.where == Where::Done ? 1 : 0;
    st.waiting = s.measure(Metric::Waiting, procs);
    st.turnaround = s.measure(Metric::Turnaround, procs);
    st.response = s.measure(Metric::Response, procs);
    st.switches = s.switches;
    st.busy = s.time ? double(s.busy) / s.time : 0;
    return st;
}

QString SchedView::summary() const
{
    const Stats s = stats();
    return QString("%1: done after %2 ticks. Waiting %3, turnaround %4, response %5 on average; %6 context switches")
        .arg(Schedulers::displayName(key))
        .arg(s.time)
        .arg(s.waiting, 0, 'f', 2)
        .arg(s.turnaround, 0, 'f', 2)
        .arg(s.response, 0, 'f', 2)
        .arg(s.switches);
}

// --- Playback --------------------------------------------------------------

void SchedView::play()
{
    if (isFinished()) show(0, false);
    setRunning(true);
}

void SchedView::pause()
{
    setRunning(false);
}

void SchedView::stepOnce()
{
    setRunning(false);
    if (isFinished()) {
        show(0, false);
        return;
    }
    show(shown + 1, true);
    if (isFinished()) emit finished(summary());
}

void SchedView::restart()
{
    const bool was = running;
    setRunning(false);
    show(0, false);
    if (was) setRunning(true);
}

void SchedView::finishNow()
{
    setRunning(false);
    show(int(steps.size()) - 1, false);
    emit finished(summary());
}

void SchedView::jumpToTime(int time)
{
    show(indexAtTime(time), false);
}

void SchedView::setStepsPerSecond(double sps)
{
    stepsPerSecond = std::max(0.1, sps);
}

void SchedView::setRightInset(int px)
{
    rightInset = std::max(0, px);
    from = Scene();
    update();
}

void SchedView::setRunning(bool on)
{
    if (on == running) return;
    running = on;
    if (on) {
        stepBudget = 1.0;
        frameClock.start();
        timer->start();
    }
    emit runningChanged(on);
}

void SchedView::onTick()
{
    if (progress < 1.0) {
        const int ms = transitionMs();
        progress = ms ? std::min(1.0, transitionClock.elapsed() / double(ms)) : 1.0;
        update();
    }
    if (running) {
        stepBudget += stepsPerSecond * std::min<qint64>(frameClock.restart(), 100) / 1000.0;
        if (stepBudget >= 1.0) {
            const int count = int(stepBudget);
            stepBudget -= count;
            show(std::min(shown + count, int(steps.size()) - 1), true);
            if (isFinished()) {
                setRunning(false);
                emit finished(summary());
            }
        }
    }
    if (!running && progress >= 1.0) timer->stop();
}

void SchedView::show(int index, bool animate)
{
    from = drawnScene();
    shown = std::clamp(index, 0, int(steps.size()) - 1);
    progress = animate && transitionMs() > 0 ? 0.0 : 1.0;
    transitionClock.start();
    if (progress < 1.0) timer->start();
    emitState();
    update();
}

int SchedView::transitionMs() const
{
    return stepsPerSecond > 25 ? 0 : std::clamp(int(800.0 / stepsPerSecond), 0, 420);
}

void SchedView::emitState()
{
    emit codeLineChanged(current().line);
    emit statsChanged(stats());
    const Step &s = current();
    emit noteChanged(s.event == Event::Start ? QString("Press Play or Step to run %1").arg(Schedulers::displayName(key))
                                             : QString("t = %1: %2. %3").arg(s.state.time).arg(s.title, s.note));
}

// --- Geometry --------------------------------------------------------------

SchedView::Geometry SchedView::geometry() const
{
    Geometry g;
    const double w = width() - rightInset, h = height();
    const double margin = 12;
    g.panel = QRectF(margin, margin, w - 2 * margin, 62);
    const double top = g.panel.bottom() + 12;
    const double machineH = std::clamp((h - top) * 0.44, 170.0, 300.0);
    g.machine = QRectF(margin, top, w - 2 * margin, machineH);
    g.gantt = QRectF(margin, g.machine.bottom() + 16, w - 2 * margin, h - g.machine.bottom() - 16 - margin);

    // Arriving | ready queue(s) | CPU | done
    const double inner = g.machine.top() + 22;
    const double colH = g.machine.bottom() - inner;
    const double arrivingW = 84, doneW = 104, cpuW = std::clamp(g.machine.width() * 0.18, 110.0, 170.0), gap = 22;
    g.arriving = QRectF(g.machine.left(), inner, arrivingW, colH);
    g.done = QRectF(g.machine.right() - doneW, inner, doneW, colH);
    g.cpu = QRectF(g.done.left() - gap - cpuW, inner, cpuW, colH);
    g.queues = QRectF(g.arriving.right() + gap, inner, g.cpu.left() - gap - g.arriving.right() - gap, colH);
    const int n = std::max(1, int(procs.size()));
    g.chipH = std::clamp(colH / n - 4, 14.0, 32.0);
    const double boxH = std::min(colH, std::max(g.chipH * 2.4, 64.0));
    g.cpuBox = QRectF(g.cpu.left(), g.cpu.center().y() - boxH / 2 - 8, g.cpu.width(), boxH);
    return g;
}

QRectF SchedView::queueRow(const Geometry &g, int level) const
{
    const int levels = scheduler->levels();
    const double h = g.queues.height() / levels;
    return QRectF(g.queues.left(), g.queues.top() + level * h, g.queues.width(), h);
}

SchedView::Scene SchedView::scene(const Geometry &g, const Step &step) const
{
    Scene sc;
    const State &s = step.state;
    const int n = int(procs.size());
    const double chipH = g.chipH;

    int arriving = 0, finished = 0;
    QVector<int> doneOrder;
    for (int p = 0; p < n; ++p)
        if (s.procs[p].where == Where::Done) doneOrder << p;
    std::stable_sort(doneOrder.begin(), doneOrder.end(), [&s](int a, int b) { return s.procs[a].finish < s.procs[b].finish; });

    for (int p = 0; p < n; ++p) {
        if (s.procs[p].where != Where::Arriving) continue;
        sc[p] = QRectF(g.arriving.left(), g.arriving.top() + arriving * (chipH + 4), g.arriving.width(), chipH);
        ++arriving;
    }
    for (int p : doneOrder) {
        sc[p] = QRectF(g.done.left(), g.done.top() + finished * (chipH + 4), g.done.width(), chipH);
        ++finished;
    }
    // Queues: the front is on the right, next to the CPU; long queues wrap into more rows
    const double gap = 6, minW = 46;
    for (int level = 0; level < s.queues.size(); ++level) {
        const QRectF row = queueRow(g, level);
        const QRectF lane(row.left(), row.top() + 20, row.width(), row.height() - 24);
        const int cols = std::max(1, std::min(n, int((lane.width() + gap) / (minW + gap))));
        const int rows = (n + cols - 1) / cols;
        const double w = std::min(84.0, (lane.width() + gap) / cols - gap);
        const double h = std::min(chipH + 4, (lane.height() - 8 - (rows - 1) * gap) / rows);
        const QVector<int> &q = s.queues[level];
        const int used = std::max(1, (int(q.size()) + cols - 1) / cols);
        const double top = lane.center().y() - (used * h + (used - 1) * gap) / 2;
        for (int i = 0; i < q.size(); ++i) {
            const int r = i / cols, c = i % cols;
            sc[q[i]] = QRectF(lane.right() - (c + 1) * w - c * gap, top + r * (h + gap), w, h);
        }
    }
    if (s.running >= 0) sc[s.running] = g.cpuBox.adjusted(12, 10, -12, -10);
    return sc;
}

SchedView::Scene SchedView::drawnScene() const
{
    const Scene to = scene(geometry(), current());
    if (progress >= 1.0 || from.isEmpty()) return to;
    Scene now;
    const double t = ease(progress);
    for (auto it = to.cbegin(); it != to.cend(); ++it) now[it.key()] = from.contains(it.key()) ? lerp(from[it.key()], it.value(), t) : it.value();
    return now;
}

// --- Painting --------------------------------------------------------------

void SchedView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Palette::kBackground);
    p.setRenderHint(QPainter::Antialiasing);
    const Geometry g = geometry();
    paintPanel(p, g);
    paintMachine(p, g);

    int total = steps.last().state.time;
    for (const Process &pr : procs) total = std::max(total, pr.arrival + 1);
    Gantt gantt;
    gantt.arrange(g.gantt, int(procs.size()), total, true, true, kGanttRow);
    gantt.paint(p, procs, current().state, font());
}

void SchedView::paintPanel(QPainter &p, const Geometry &g)
{
    p.setPen(Qt::NoPen);
    p.setBrush(Palette::kPanel);
    p.drawRoundedRect(g.panel, 8, 8);
    const QRectF in = g.panel.adjusted(14, 8, -14, -8);
    const Step &s = current();

    QFont f = font();
    f.setPixelSize(13);
    f.setBold(true);
    const QString clock = QString("t = %1").arg(s.state.time);
    const double cw = QFontMetrics(f).horizontalAdvance(clock) + 16;
    const QRectF pill(in.left(), in.top(), cw, 22);
    p.setBrush(Palette::kEmpty);
    p.drawRoundedRect(pill, 6, 6);
    p.setFont(f);
    p.setPen(Palette::kText);
    p.drawText(pill, Qt::AlignCenter, clock);

    f.setPixelSize(14);
    p.setFont(f);
    const QString title = s.event == Event::Start ? Schedulers::displayName(key) : s.title;
    const QColor ring = ringFor(s.event);
    p.setPen(ring.isValid() ? ring : Palette::kText);
    p.drawText(QRectF(pill.right() + 12, in.top(), in.width() - cw - 12, 22), Qt::AlignLeft | Qt::AlignVCenter, title);

    f.setPixelSize(12);
    f.setBold(false);
    p.setFont(f);
    p.setPen(Palette::kDim);
    const QString note = s.event == Event::Start ? Schedulers::about(key) : s.note;
    p.drawText(QRectF(in.left(), in.top() + 26, in.width(), 18), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f).elidedText(note, Qt::ElideRight, int(in.width())));
}

void SchedView::paintChip(QPainter &p, const QRectF &r, int process, const Step &step) const
{
    const State &s = step.state;
    const ProcessState &ps = s.procs[process];
    const Process &pr = procs[process];
    const QColor c = Palette::process(process);
    const double radius = std::min(6.0, r.height() * 0.3);

    const bool arriving = ps.where == Where::Arriving;
    p.setPen(arriving ? QPen(Palette::mix(c, Palette::kBackground, 0.3), 1, Qt::DashLine) : QPen(c.lighter(140), 1));
    p.setBrush(arriving ? Palette::mix(c, Palette::kBackground, 0.8) : ps.where == Where::Done ? Palette::mix(c, Palette::kBackground, 0.45) : c);
    p.drawRoundedRect(r, radius, radius);

    // How much of its work is done
    if (!arriving && ps.where != Where::Done && r.height() >= 16) {
        const double frac = 1.0 - double(ps.remaining) / pr.burst;
        const QRectF bar(r.left() + 5, r.bottom() - 5, (r.width() - 10), 2.5);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 90));
        p.drawRect(bar);
        p.setBrush(QColor(255, 255, 255, 200));
        p.drawRect(QRectF(bar.left(), bar.top(), bar.width() * frac, bar.height()));
    }

    QFont f = font();
    f.setPixelSize(int(std::clamp(r.height() * 0.46, 9.0, 14.0)));
    f.setBold(true);
    p.setFont(f);
    p.setPen(arriving ? Palette::kDim : Palette::kText);
    const QRectF text = r.adjusted(7, 0, -7, r.height() >= 16 ? -3 : 0);
    p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, pr.name);

    QString detail;
    if (arriving) detail = QString("at %1").arg(pr.arrival);
    else if (ps.where == Where::Done) detail = QString("waited %1").arg(s.waited(process, procs));
    else if (scheduler->usesPriority()) detail = QString("p%1 · %2").arg(pr.priority).arg(ps.remaining);
    else detail = QString::number(ps.remaining);
    QFont small = f;
    small.setBold(false);
    small.setPixelSize(std::max(8, f.pixelSize() - 2));
    if (QFontMetrics(f).horizontalAdvance(pr.name) + QFontMetrics(small).horizontalAdvance(detail) + 8 < text.width()) {
        p.setFont(small);
        p.setPen(arriving ? Palette::kQuiet : QColor(255, 255, 255, 190));
        p.drawText(text, Qt::AlignRight | Qt::AlignVCenter, detail);
    }

    // What just happened to it
    QColor ring = step.process == process ? ringFor(step.event) : QColor();
    if (step.event == Event::Preempt && step.other == process) ring = Palette::kPath;
    if (ring.isValid()) {
        const double t = progress;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(ring, 2.0 + 2.0 * (1.0 - t)));
        p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), radius + 1, radius + 1);
    }
}

void SchedView::paintMachine(QPainter &p, const Geometry &g)
{
    const Step &step = current();
    const State &s = step.state;
    QFont f = font();
    f.setPixelSize(12);
    f.setBold(true);
    p.setFont(f);

    auto header = [&](const QRectF &col, const QString &text, const QColor &color = Palette::kDim) {
        p.setFont(f);
        p.setPen(color);
        p.drawText(QRectF(col.left(), g.machine.top(), col.width() + 40, 18), Qt::AlignLeft | Qt::AlignVCenter, text);
    };
    header(g.arriving, "Arriving");
    header(g.done, "Done");
    header(g.cpu, "CPU");

    // Ready queues, each with its title, and an arrow toward the CPU
    for (int level = 0; level < scheduler->levels(); ++level) {
        const QRectF row = queueRow(g, level);
        QFont qf = f;
        qf.setBold(scheduler->levels() == 1);
        qf.setPixelSize(scheduler->levels() == 1 ? 12 : 11);
        p.setFont(qf);
        p.setPen(Palette::kDim);
        const QRectF titleRect = scheduler->levels() == 1 ? QRectF(row.left(), g.machine.top(), row.width(), 18) : QRectF(row.left(), row.top(), row.width(), 16);
        p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(qf).elidedText(scheduler->queueTitle(level), Qt::ElideRight, int(titleRect.width())));
        const QRectF lane(row.left(), row.top() + 20, row.width(), row.height() - 24);
        p.setPen(QPen(Palette::kEmptyBorder, 1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(lane.adjusted(-4, 0, 4, 0), 6, 6);
        // Arrow from the front of this queue to the CPU
        const double y = lane.center().y();
        p.setPen(QPen(Palette::kQuiet, 1.2));
        p.drawLine(QPointF(lane.right() + 7, y), QPointF(g.cpuBox.left() - 4, g.cpuBox.center().y()));
    }
    // CPU to done
    p.setPen(QPen(Palette::kQuiet, 1.2));
    p.drawLine(QPointF(g.cpuBox.right() + 4, g.cpuBox.center().y()), QPointF(g.done.left() - 6, g.cpuBox.center().y()));
    QPolygonF head;
    head << QPointF(g.done.left() - 4, g.cpuBox.center().y()) << QPointF(g.done.left() - 10, g.cpuBox.center().y() - 4)
         << QPointF(g.done.left() - 10, g.cpuBox.center().y() + 4);
    p.setBrush(Palette::kQuiet);
    p.setPen(Qt::NoPen);
    p.drawPolygon(head);

    // The CPU itself
    p.setPen(QPen(s.running >= 0 ? Palette::kEdge.lighter(130) : Palette::kEmptyBorder, 1.5));
    p.setBrush(Palette::kEmpty);
    p.drawRoundedRect(g.cpuBox, 10, 10);
    if (s.switching > 0 || step.event == Event::Switch) {
        hatch(p, g.cpuBox.adjusted(3, 3, -3, -3), Palette::kSwitch, 6);
    }
    QFont small = font();
    small.setPixelSize(11);
    p.setFont(small);
    if (s.running < 0) {
        p.setPen(Palette::kQuiet);
        p.drawText(g.cpuBox, Qt::AlignCenter, "idle");
    }
    // Quantum: one dot per tick it may run
    if (s.running >= 0) {
        const int q = scheduler->quantumFor(s.procs[s.running].level);
        QString below;
        if (step.event == Event::Switch || s.switching > 0) below = "switching";
        if (q > 0 && q <= 16) {
            const double d = 7, gap = 4;
            const double w = q * d + (q - 1) * gap;
            for (int i = 0; i < q; ++i) {
                const QRectF dot(g.cpuBox.center().x() - w / 2 + i * (d + gap), g.cpuBox.bottom() + 8, d, d);
                p.setPen(QPen(Palette::kEdge, 1));
                p.setBrush(i < s.procs[s.running].used ? Palette::kText : Qt::NoBrush);
                p.drawEllipse(dot);
            }
            if (below.isEmpty()) below = "quantum";
            p.setPen(Palette::kQuiet);
            p.drawText(QRectF(g.cpuBox.left(), g.cpuBox.bottom() + 18, g.cpuBox.width(), 14), Qt::AlignCenter, below);
        } else if (!below.isEmpty()) {
            p.setPen(Palette::kQuiet);
            p.drawText(QRectF(g.cpuBox.left(), g.cpuBox.bottom() + 6, g.cpuBox.width(), 14), Qt::AlignCenter, below);
        }
    }

    // The processes
    const Scene sc = drawnScene();
    for (auto it = sc.cbegin(); it != sc.cend(); ++it) {
        if (it.key() == step.process || it.key() == step.other) continue;
        paintChip(p, it.value(), it.key(), step);
    }
    for (int k : {step.other, step.process})
        if (k >= 0 && sc.contains(k)) paintChip(p, sc[k], k, step);
}

// --- Mouse: click or drag on the timeline to jump ----------------------------

void SchedView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && geometry().gantt.contains(event->pos())) {
        setRunning(false);
        jumpToX(event->pos().x());
    }
}

void SchedView::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->buttons() & Qt::LeftButton) && geometry().gantt.adjusted(-40, -40, 40, 40).contains(event->pos())) jumpToX(event->pos().x());
}

void SchedView::jumpToX(double x)
{
    int total = steps.last().state.time;
    for (const Process &pr : procs) total = std::max(total, pr.arrival + 1);
    Gantt gantt;
    gantt.arrange(geometry().gantt, int(procs.size()), total, true, true, kGanttRow);
    jumpToTime(gantt.timeAt(x));
}
