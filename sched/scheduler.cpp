#include "scheduler.h"

#include <algorithm>
#include <numeric>

QString metricName(Metric m)
{
    switch (m) {
    case Metric::Waiting: return "average waiting";
    case Metric::Turnaround: return "average turnaround";
    case Metric::Response: return "average response";
    case Metric::LongestWait: return "longest wait";
    }
    return {};
}

// --- State -----------------------------------------------------------------

int State::waited(int p, const QVector<Process> &list) const
{
    const ProcessState &s = procs[p];
    if (s.where == Where::Arriving) return 0;
    const int end = s.finish >= 0 ? s.finish : time;
    return std::max(0, end - list[p].arrival - (list[p].burst - s.remaining));
}

int State::turnaround(int p, const QVector<Process> &list) const
{
    const ProcessState &s = procs[p];
    if (s.where == Where::Arriving) return 0;
    return (s.finish >= 0 ? s.finish : time) - list[p].arrival;
}

int State::response(int p, const QVector<Process> &list) const
{
    const ProcessState &s = procs[p];
    if (s.where == Where::Arriving) return 0;
    return (s.firstRun >= 0 ? s.firstRun : time) - list[p].arrival;
}

bool State::allDone() const
{
    return std::all_of(procs.cbegin(), procs.cend(), [](const ProcessState &s) { return s.where == Where::Done; });
}

double State::measure(Metric m, const QVector<Process> &list) const
{
    if (procs.isEmpty()) return 0;
    double sum = 0, most = 0;
    for (int p = 0; p < procs.size(); ++p) {
        const int v = m == Metric::Turnaround ? turnaround(p, list) : m == Metric::Response ? response(p, list) : waited(p, list);
        sum += v;
        most = std::max<double>(most, v);
    }
    return m == Metric::LongestWait ? most : sum / procs.size();
}

// --- Scheduler -------------------------------------------------------------

Scheduler::Scheduler(const Options &options)
    : o(options)
{
    o.quantum = std::max(1, o.quantum);
    o.switchCost = std::max(0, o.switchCost);
}

QString Scheduler::queueTitle(int) const
{
    return "Ready queue";
}

int Scheduler::quantumFor(int) const
{
    return 0;
}

int Scheduler::sortKey(const State &, int) const
{
    return 0;
}

bool Scheduler::preempts(const State &, int, int) const
{
    return false;
}

QString Scheduler::preemptReason(const State &, int, int) const
{
    return {};
}

void Scheduler::expired(State &s, int p) const
{
    s.procs[p].used = 0;
    enqueue(s, p);
}

QString Scheduler::joinText(int, bool) const
{
    return "joins the back of the queue";
}

void Scheduler::enqueue(State &s, int p) const
{
    QVector<int> &q = s.queues[s.procs[p].level];
    if (!sorted()) {
        q << p;
        return;
    }
    // Behind everyone with the same key: first come, first served among equals
    const int key = sortKey(s, p);
    int at = 0;
    while (at < q.size() && sortKey(s, q[at]) <= key) ++at;
    q.insert(at, p);
}

int Scheduler::front(const State &s) const
{
    for (const QVector<int> &q : s.queues)
        if (!q.isEmpty()) return q.front();
    return -1;
}

QVector<Step> Scheduler::run(const QVector<Process> &processes)
{
    list = &processes;
    const QVector<Process> &L = processes;
    const int n = int(L.size());
    QVector<Step> steps;
    State s;
    s.procs.resize(n);
    for (int p = 0; p < n; ++p) s.procs[p].remaining = L[p].burst;
    s.queues.resize(levels());

    auto record = [&](Event e, int p, int other, const QString &title, const QString &note) {
        Step step;
        step.state = s;
        step.event = e;
        step.process = p;
        step.other = other;
        step.line = lineFor(e);
        step.title = title;
        step.note = note;
        steps << step;
    };
    auto ticks = [](int t) { return t == 1 ? QString("1 tick") : QString("%1 ticks").arg(t); };
    auto name = [&L](int p) { return L[p].name; };

    record(Event::Start, -1, -1, "Ready", n ? QString("%1 processes, %2 ticks of work in all").arg(n).arg(std::accumulate(L.begin(), L.end(), 0, [](int a, const Process &p) { return a + p.burst; }))
                                          : QString("No processes"));
    if (n == 0) {
        record(Event::End, -1, -1, "Done", "Nothing to run");
        return steps;
    }

    // A slice grows while the same process keeps running
    auto addSlice = [&s](int who) {
        if (!s.cpu.isEmpty() && s.cpu.last().process == who && s.cpu.last().end == s.time) ++s.cpu.last().end;
        else s.cpu << Slice{s.time, s.time + 1, who};
    };

    for (int guard = 0; guard < 100000; ++guard) {
        // 1. New arrivals
        for (int p = 0; p < n; ++p) {
            if (s.procs[p].where != Where::Arriving || L[p].arrival != s.time) continue;
            s.procs[p].where = Where::Ready;
            s.procs[p].level = 0;
            s.procs[p].used = 0;
            enqueue(s, p);
            const QString needs = usesPriority() ? QString("It needs %1 and has priority %2").arg(ticks(L[p].burst)).arg(L[p].priority)
                                                 : QString("It needs %1").arg(ticks(L[p].burst));
            record(Event::Arrive, p, -1, QString("%1 arrives").arg(name(p)), QString("%1, and %2").arg(needs, joinText(0, true)));
        }

        // 2. The running process is done
        if (s.running >= 0 && s.switching == 0 && s.procs[s.running].remaining == 0) {
            const int p = s.running;
            s.procs[p].where = Where::Done;
            s.procs[p].finish = s.time;
            s.running = -1;
            record(Event::Finish, p, -1, QString("%1 is done").arg(name(p)),
                   QString("Turnaround %1 (arrived at %2, done at %3), of which it waited %4")
                       .arg(ticks(s.turnaround(p, L))).arg(L[p].arrival).arg(s.time).arg(ticks(s.waited(p, L))));
        }

        // 3. Everyone back to the top queue now and then
        if (boostEvery() > 0 && s.time > 0 && s.time % boostEvery() == 0) {
            bool lower = s.running >= 0 && s.procs[s.running].level > 0;
            for (int l = 1; l < s.queues.size(); ++l) lower = lower || !s.queues[l].isEmpty();
            if (lower) {
                QVector<int> all;
                for (const QVector<int> &q : s.queues) all << q;
                for (QVector<int> &q : s.queues) q.clear();
                s.queues[0] = all;
                for (int p = 0; p < n; ++p) {
                    if (s.procs[p].where == Where::Ready || s.procs[p].where == Where::Running) {
                        s.procs[p].level = 0;
                        s.procs[p].used = 0;
                    }
                }
                record(Event::Boost, -1, -1, "Everyone moves up",
                       QString("%1 ticks are up: every process goes back to the top queue, so the ones below don't starve").arg(boostEvery()));
            }
        }

        // 4. The quantum is used up
        if (s.running >= 0 && s.switching == 0) {
            const int p = s.running;
            const int q = quantumFor(s.procs[p].level);
            if (q > 0 && s.procs[p].used >= q) {
                const int from = s.procs[p].level;
                s.running = -1;
                s.procs[p].where = Where::Ready;
                expired(s, p);
                const QString where = s.procs[p].level != from ? QString("moves down to queue %1").arg(s.procs[p].level)
                                                                : QString("goes to the back of %1").arg(levels() > 1 ? QString("queue %1").arg(from) : QString("the queue"));
                record(Event::Expire, p, -1, QString("%1's time is up").arg(name(p)),
                       QString("It has run its quantum of %1 and still needs %2, so it %3").arg(ticks(q), ticks(s.procs[p].remaining), where));
            }
        }

        // 5. Someone ready should run instead
        if (s.running >= 0 && s.switching == 0) {
            const int f = front(s);
            if (f >= 0 && preempts(s, f, s.running)) {
                const int p = s.running;
                const QString why = preemptReason(s, f, p);
                s.running = -1;
                s.procs[p].where = Where::Ready;
                enqueue(s, p);
                record(Event::Preempt, p, f, QString("%1 takes the CPU from %2").arg(name(f), name(p)), why);
            }
        }

        if (s.allDone()) {
            record(Event::End, -1, -1, "All done",
                   QString("Every process is done after %1. Waiting on average %2, turnaround %3")
                       .arg(ticks(s.time))
                       .arg(s.measure(Metric::Waiting, L), 0, 'f', 2)
                       .arg(s.measure(Metric::Turnaround, L), 0, 'f', 2));
            break;
        }

        // 6. A free CPU takes the next one
        if (s.running < 0) {
            const int f = front(s);
            if (f >= 0) {
                s.queues[s.procs[f].level].removeFirst();
                s.running = f;
                s.procs[f].where = Where::Running;
                QString note = QString("It still needs %1").arg(ticks(s.procs[f].remaining));
                if (quantumFor(s.procs[f].level) > 0)
                    note += QString(", and may run for %1").arg(ticks(quantumFor(s.procs[f].level) - s.procs[f].used));
                if (s.lastRan >= 0 && s.lastRan != f) {
                    ++s.switches;
                    s.switching = o.switchCost;
                    if (o.switchCost > 0) note += QString(". Switching from %1 takes %2 first").arg(name(s.lastRan), ticks(o.switchCost));
                }
                s.lastRan = f;   // its registers are in the CPU from now on
                record(Event::Dispatch, f, -1, QString("%1 gets the CPU").arg(name(f)), note);
            }
        }

        // 7. One tick goes by
        if (s.running >= 0 && s.switching > 0) {
            addSlice(kSwitch);
            --s.switching;
            ++s.time;
            record(Event::Switch, s.running, -1, QString("Switching to %1").arg(name(s.running)),
                   "Saving the old process's registers and loading the new one's: the CPU does no work for anyone");
        } else if (s.running >= 0) {
            const int p = s.running;
            ProcessState &ps = s.procs[p];
            if (ps.firstRun < 0) ps.firstRun = s.time;
            --ps.remaining;
            ++ps.used;
            ++s.busy;
            s.lastRan = p;
            addSlice(p);
            ++s.time;
            QString note = ps.remaining ? QString("%1 left").arg(ticks(ps.remaining)) : QString("That was its last tick");
            const int q = quantumFor(ps.level);
            if (q > 0 && ps.remaining) note += QString(", %1 of its quantum of %2 used").arg(ps.used).arg(q);
            record(Event::Run, p, -1, QString("%1 runs").arg(name(p)), note);
        } else {
            ++s.time;
            record(Event::Idle, -1, -1, "The CPU is idle", "Nothing is ready to run");
        }
    }
    return steps;
}

// --- The schedulers --------------------------------------------------------

namespace {

class Fcfs : public Scheduler
{
public:
    using Scheduler::Scheduler;
    QString key() const override { return "FCFS"; }
    QStringList pseudocode() const override
    {
        return {"every tick:", "  arrivals join the back of the queue", "  if the running one is done: it leaves",
                "  if the CPU is free: take the front", "  run it for one tick"};
    }

protected:
    int lineFor(Event e) const override
    {
        switch (e) {
        case Event::Arrive: return 1;
        case Event::Finish: return 2;
        case Event::Dispatch:
        case Event::Switch:
        case Event::Idle: return 3;
        case Event::Run: return 4;
        default: return -1;
        }
    }
};

class Sjf : public Scheduler
{
public:
    using Scheduler::Scheduler;
    QString key() const override { return "SJF"; }
    QString queueTitle(int) const override { return "Ready queue, shortest first"; }
    QStringList pseudocode() const override
    {
        return {"every tick:", "  arrivals join the queue, shortest first", "  if the running one is done: it leaves",
                "  if the CPU is free: take the shortest", "  run it for one tick, until done"};
    }

protected:
    bool sorted() const override { return true; }
    int sortKey(const State &, int p) const override { return (*list)[p].burst; }
    QString joinText(int, bool) const override { return "joins the queue behind the shorter ones"; }
    int lineFor(Event e) const override
    {
        switch (e) {
        case Event::Arrive: return 1;
        case Event::Finish: return 2;
        case Event::Dispatch:
        case Event::Switch:
        case Event::Idle: return 3;
        case Event::Run: return 4;
        default: return -1;
        }
    }
};

class Srtf : public Scheduler
{
public:
    using Scheduler::Scheduler;
    QString key() const override { return "SRTF"; }
    QString queueTitle(int) const override { return "Ready queue, least time left first"; }
    QStringList pseudocode() const override
    {
        return {"every tick:", "  arrivals join the queue, least left first", "  if the running one is done: it leaves",
                "  if the front needs less: swap them", "  if the CPU is free: take the front", "  run it for one tick"};
    }

protected:
    bool sorted() const override { return true; }
    int sortKey(const State &s, int p) const override { return s.procs[p].remaining; }
    bool preempts(const State &s, int front, int running) const override { return s.procs[front].remaining < s.procs[running].remaining; }
    QString preemptReason(const State &s, int front, int running) const override
    {
        return QString("%1 needs only %2 more, %3 still needs %4: %3 goes back to the queue")
            .arg((*list)[front].name)
            .arg(s.procs[front].remaining)
            .arg((*list)[running].name)
            .arg(s.procs[running].remaining);
    }
    QString joinText(int, bool) const override { return "joins the queue behind the ones with less time left"; }
    int lineFor(Event e) const override
    {
        switch (e) {
        case Event::Arrive: return 1;
        case Event::Finish: return 2;
        case Event::Preempt: return 3;
        case Event::Dispatch:
        case Event::Switch:
        case Event::Idle: return 4;
        case Event::Run: return 5;
        default: return -1;
        }
    }
};

class RoundRobin : public Scheduler
{
public:
    using Scheduler::Scheduler;
    QString key() const override { return "RoundRobin"; }
    QString queueTitle(int) const override { return QString("Ready queue, %1 each").arg(o.quantum == 1 ? QString("1 tick") : QString("%1 ticks").arg(o.quantum)); }
    int quantumFor(int) const override { return o.quantum; }
    QStringList pseudocode() const override
    {
        return {"every tick:", "  arrivals join the back of the queue", "  if the running one is done: it leaves",
                QString("  if it ran %1 %2: back of the queue").arg(o.quantum).arg(o.quantum == 1 ? "tick" : "ticks"),
                "  if the CPU is free: take the front", "  run it for one tick"};
    }

protected:
    int lineFor(Event e) const override
    {
        switch (e) {
        case Event::Arrive: return 1;
        case Event::Finish: return 2;
        case Event::Expire: return 3;
        case Event::Dispatch:
        case Event::Switch:
        case Event::Idle: return 4;
        case Event::Run: return 5;
        default: return -1;
        }
    }
};

class PriorityScheduler : public Scheduler
{
public:
    using Scheduler::Scheduler;
    QString key() const override { return "Priority"; }
    QString queueTitle(int) const override { return "Ready queue, most important first"; }
    bool usesPriority() const override { return true; }
    QStringList pseudocode() const override
    {
        return {"every tick:", "  arrivals join the queue, most important first", "  if the running one is done: it leaves",
                "  if the front is more important: swap them", "  if the CPU is free: take the front", "  run it for one tick"};
    }

protected:
    bool sorted() const override { return true; }
    int sortKey(const State &, int p) const override { return (*list)[p].priority; }
    bool preempts(const State &, int front, int running) const override { return (*list)[front].priority < (*list)[running].priority; }
    QString preemptReason(const State &, int front, int running) const override
    {
        return QString("%1 has priority %2, %3 only %4: %3 goes back to the queue")
            .arg((*list)[front].name)
            .arg((*list)[front].priority)
            .arg((*list)[running].name)
            .arg((*list)[running].priority);
    }
    QString joinText(int, bool) const override { return "joins the queue behind the more important ones"; }
    int lineFor(Event e) const override
    {
        switch (e) {
        case Event::Arrive: return 1;
        case Event::Finish: return 2;
        case Event::Preempt: return 3;
        case Event::Dispatch:
        case Event::Switch:
        case Event::Idle: return 4;
        case Event::Run: return 5;
        default: return -1;
        }
    }
};

class Mlfq : public Scheduler
{
public:
    using Scheduler::Scheduler;
    QString key() const override { return "MLFQ"; }
    int levels() const override { return 3; }
    int quantumFor(int level) const override { return o.quantum << level; }
    QString queueTitle(int level) const override { return QString("Queue %1, %2 ticks each").arg(level).arg(quantumFor(level)); }
    QStringList pseudocode() const override
    {
        return {"every tick:",
                "  arrivals join the top queue",
                "  if the running one is done: it leaves",
                QString("  every %1 ticks: everyone to the top").arg(kBoostEvery),
                "  if its quantum is used up: one queue down",
                "  if a higher queue has one: swap them",
                "  if the CPU is free: take the highest front",
                "  run it for one tick"};
    }

protected:
    int boostEvery() const override { return kBoostEvery; }
    void expired(State &s, int p) const override
    {
        s.procs[p].level = std::min(s.procs[p].level + 1, levels() - 1);
        s.procs[p].used = 0;
        enqueue(s, p);
    }
    bool preempts(const State &s, int front, int running) const override { return s.procs[front].level < s.procs[running].level; }
    QString preemptReason(const State &s, int front, int running) const override
    {
        return QString("%1 is in queue %2, higher than %3 in queue %4: %3 goes back to the end of its queue")
            .arg((*list)[front].name)
            .arg(s.procs[front].level)
            .arg((*list)[running].name)
            .arg(s.procs[running].level);
    }
    QString joinText(int, bool) const override { return "joins the top queue"; }
    int lineFor(Event e) const override
    {
        switch (e) {
        case Event::Arrive: return 1;
        case Event::Finish: return 2;
        case Event::Boost: return 3;
        case Event::Expire: return 4;
        case Event::Preempt: return 5;
        case Event::Dispatch:
        case Event::Switch:
        case Event::Idle: return 6;
        case Event::Run: return 7;
        default: return -1;
        }
    }
};

}

namespace Schedulers {

QStringList keys()
{
    return {"FCFS", "SJF", "SRTF", "RoundRobin", "Priority", "MLFQ"};
}

QString displayName(const QString &key)
{
    if (key == "FCFS") return "First Come, First Served";
    if (key == "SJF") return "Shortest Job First";
    if (key == "SRTF") return "Shortest Time Left";
    if (key == "RoundRobin") return "Round Robin";
    if (key == "Priority") return "Priority";
    if (key == "MLFQ") return "Multilevel Feedback";
    return key;
}

QString about(const QString &key)
{
    if (key == "FCFS") return "Runs the processes in the order they arrive, each until it is done";
    if (key == "SJF") return "When the CPU is free, takes the shortest process; it then runs until it is done";
    if (key == "SRTF") return "Always runs the process with the least time left, taking the CPU away when a shorter one arrives";
    if (key == "RoundRobin") return "Everyone takes turns: a process runs for one quantum, then goes to the back of the queue";
    if (key == "Priority") return "Always runs the most important process (priority 1 first), taking the CPU away when a more important one arrives";
    if (key == "MLFQ")
        return "Several queues: a process that uses up its quantum moves down to a queue with a longer quantum. "
               "Short processes stay on top without the scheduler knowing their length";
    return {};
}

std::unique_ptr<Scheduler> create(const QString &key, const Options &options)
{
    if (key == "SJF") return std::make_unique<Sjf>(options);
    if (key == "SRTF") return std::make_unique<Srtf>(options);
    if (key == "RoundRobin") return std::make_unique<RoundRobin>(options);
    if (key == "Priority") return std::make_unique<PriorityScheduler>(options);
    if (key == "MLFQ") return std::make_unique<Mlfq>(options);
    return std::make_unique<Fcfs>(options);
}

}
