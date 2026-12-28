#include "sched/scheduler.h"

#include <QtTest>

class TestSched : public QObject
{
    Q_OBJECT

private:
    static QVector<Process> procs(const QVector<QVector<int>> &rows)   // {arrival, burst, priority}
    {
        QVector<Process> list;
        for (const QVector<int> &r : rows) list << Process{Workloads::nameFor(int(list.size())), r[0], r[1], r.size() > 2 ? r[2] : 3};
        return list;
    }

    static State finish(const QString &key, const QVector<Process> &list, int quantum = 3, int switchCost = 0)
    {
        return Schedulers::create(key, Options{quantum, switchCost})->run(list).last().state;
    }

    static double average(const QString &key, const QVector<Process> &list, Metric m, int quantum = 3)
    {
        return finish(key, list, quantum).measure(m, list);
    }

    // The ticks each process ran, in order
    static QVector<QVector<QPair<int, int>>> runs(const State &s, int n)
    {
        QVector<QVector<QPair<int, int>>> r(n);
        for (const Slice &sl : s.cpu)
            if (sl.process >= 0) r[sl.process] << qMakePair(sl.start, sl.end);
        return r;
    }

    // Everything that must hold for any scheduler and any processes
    static void checkRun(const QString &key, const QVector<Process> &list, const Options &options)
    {
        auto scheduler = Schedulers::create(key, options);
        const QVector<Step> steps = scheduler->run(list);
        const int n = int(list.size());
        QVERIFY(steps.size() >= 2);
        QCOMPARE(steps.first().event, Event::Start);
        QCOMPARE(steps.last().event, Event::End);
        const int lines = int(scheduler->pseudocode().size());
        for (int i = 0; i < steps.size(); ++i) {
            const Step &st = steps[i];
            QVERIFY2(st.line >= -1 && st.line < lines, qPrintable(QString("%1: line %2").arg(key).arg(st.line)));
            if (i > 0) QVERIFY(st.state.time >= steps[i - 1].state.time);
            QVERIFY(!st.title.isEmpty());
            // A process is in exactly one place
            int queued = 0;
            for (const QVector<int> &q : st.state.queues) queued += int(q.size());
            int ready = 0;
            for (const ProcessState &ps : st.state.procs) ready += ps.where == Where::Ready ? 1 : 0;
            QCOMPARE(queued, ready);
            if (st.state.running >= 0) QCOMPARE(st.state.procs[st.state.running].where, Where::Running);
        }

        const State &s = steps.last().state;
        QVERIFY(s.allDone());
        // Slices in order, no gaps inside a slice, no overlap
        for (int i = 1; i < s.cpu.size(); ++i) QVERIFY(s.cpu[i].start >= s.cpu[i - 1].end);
        int switchTicks = 0, changes = 0, last = -1;
        for (const Slice &sl : s.cpu) {
            QVERIFY(sl.end > sl.start);
            if (sl.process == kSwitch) switchTicks += sl.end - sl.start;
            if (sl.process >= 0) {
                if (last >= 0 && last != sl.process) ++changes;
                last = sl.process;
            }
        }
        // A process may be loaded and then lose the CPU before it runs: that is a switch too
        if (options.switchCost == 0) QCOMPARE(s.switches, changes);
        else QVERIFY(s.switches >= changes);
        QCOMPARE(switchTicks, s.switches * options.switchCost);

        const auto r = runs(s, n);
        int busy = 0;
        for (int p = 0; p < n; ++p) {
            int ran = 0;
            for (const auto &piece : r[p]) {
                QVERIFY(piece.first >= list[p].arrival);
                ran += piece.second - piece.first;
            }
            QCOMPARE(ran, list[p].burst);
            busy += ran;
            QCOMPARE(s.procs[p].finish, r[p].last().second);
            QCOMPARE(s.procs[p].firstRun, r[p].first().first);
            QCOMPARE(s.waited(p, list), s.turnaround(p, list) - list[p].burst);
            QVERIFY(s.response(p, list) <= s.waited(p, list));
            if (key == "FCFS" || key == "SJF") QCOMPARE(r[p].size(), 1);   // never interrupted
        }
        QCOMPARE(s.busy, busy);

        // The CPU never idles while someone is ready
        QVector<bool> used(s.time, false);
        for (const Slice &sl : s.cpu)
            for (int t = sl.start; t < sl.end; ++t) used[t] = true;
        for (int t = 0; t < s.time; ++t) {
            if (used[t]) continue;
            for (int p = 0; p < n; ++p)
                QVERIFY2(!(list[p].arrival <= t && s.procs[p].finish > t),
                         qPrintable(QString("%1: idle at %2 while %3 waits").arg(key).arg(t).arg(list[p].name)));
        }

        // First come, first served starts them in the order they arrived
        if (key == "FCFS")
            for (int p = 1; p < n; ++p) QVERIFY(s.procs[p].firstRun > s.procs[p - 1].firstRun);
    }

private slots:
    // Examples from "Operating System Concepts" (Silberschatz, Galvin, Gagne), chapter 5
    void textbook()
    {
        const auto fcfs = procs({{0, 24}, {0, 3}, {0, 3}});
        QCOMPARE(average("FCFS", fcfs, Metric::Waiting), 17.0);
        QCOMPARE(average("FCFS", fcfs, Metric::Turnaround), 27.0);
        QCOMPARE(average("RoundRobin", fcfs, Metric::Waiting, 4), 17.0 / 3);

        QCOMPARE(average("SJF", procs({{0, 6}, {0, 8}, {0, 7}, {0, 3}}), Metric::Waiting), 7.0);
        QCOMPARE(average("SRTF", procs({{0, 8}, {1, 4}, {2, 9}, {3, 5}}), Metric::Waiting), 6.5);
        QCOMPARE(average("Priority", procs({{0, 10, 3}, {0, 1, 1}, {0, 2, 4}, {0, 1, 5}, {0, 5, 2}}), Metric::Waiting), 8.2);

        const State rr = finish("RoundRobin", fcfs, 4);
        QCOMPARE(rr.cpu.size(), 4);
        QCOMPARE(rr.cpu[0].end, 4);
        QCOMPARE(rr.cpu[3].process, 0);
        QCOMPARE(rr.switches, 3);
    }

    // A new arrival goes into the queue before the process whose quantum just ended
    void arrivalsBeforeExpired()
    {
        const auto list = procs({{0, 4}, {2, 2}});
        const State s = finish("RoundRobin", list, 2);
        QCOMPARE(s.procs[1].finish, 4);
        QCOMPARE(s.procs[0].finish, 6);
    }

    void contextSwitches()
    {
        const auto list = procs({{0, 3}, {0, 3}, {0, 3}});
        const State none = finish("RoundRobin", list, 1, 0), one = finish("RoundRobin", list, 1, 1);
        QCOMPARE(none.time, 9);
        QCOMPARE(none.switches, 8);
        QCOMPARE(one.time, 9 + 8);
        QCOMPARE(one.cpu[1].process, kSwitch);
        QCOMPARE(finish("FCFS", list, 1, 2).time, 9 + 2 * 2);
        // Nothing to switch from when the same process goes on
        QCOMPARE(finish("RoundRobin", procs({{0, 5}}), 1, 2).time, 5);
    }

    void everySchedulerKeepsTheRules()
    {
        for (const QString &key : Schedulers::keys())
            for (const QString &w : Workloads::keys())
                for (int count : {1, 4, 8, 10})
                    for (quint32 seed = 1; seed <= 6; ++seed)
                        for (const Options &o : {Options{1, 0}, Options{3, 0}, Options{2, 1}, Options{5, 2}}) {
                            checkRun(key, Workloads::make(w, count, seed), o);
                            if (QTest::currentTestFailed()) {
                                qWarning() << key << w << count << seed << o.quantum << o.switchCost;
                                return;
                            }
                        }
    }

    // Shortest time left first gives the lowest average turnaround of all
    void shortestTimeLeftIsBest()
    {
        for (quint32 seed = 1; seed <= 40; ++seed)
            for (const QString &w : Workloads::keys()) {
                const auto list = Workloads::make(w, 8, seed);
                const double best = average("SRTF", list, Metric::Turnaround);
                for (const QString &key : Schedulers::keys())
                    QVERIFY2(best <= average(key, list, Metric::Turnaround) + 1e-9, qPrintable(key + " " + w));
                if (w == "AllAtOnce") QVERIFY(average("SJF", list, Metric::Waiting) <= average("FCFS", list, Metric::Waiting));
            }
    }

    void bigQuantumIsFirstCome()
    {
        for (quint32 seed = 1; seed <= 20; ++seed) {
            const auto list = Workloads::make("Mixed", 8, seed);
            const State rr = finish("RoundRobin", list, 20), fcfs = finish("FCFS", list);
            QCOMPARE(rr.cpu.size(), fcfs.cpu.size());
            for (int i = 0; i < rr.cpu.size(); ++i) QCOMPARE(rr.cpu[i].process, fcfs.cpu[i].process);
        }
    }

    void workloadsShowTheirPoint()
    {
        for (quint32 seed = 1; seed <= 20; ++seed) {
            // Convoy: the long one is already running when the short ones come. Only taking the CPU away helps
            const auto convoy = Workloads::make("Convoy", 6, seed);
            for (const QString &key : {"FCFS", "SJF"})
                QVERIFY2(average(key, convoy, Metric::Waiting) > 2 * average("SRTF", convoy, Metric::Waiting), qPrintable(QString("%1 seed %2: %3 vs %4").arg(key).arg(seed).arg(average(key, convoy, Metric::Waiting)).arg(average("SRTF", convoy, Metric::Waiting))));

            // Same length: taking turns makes everyone finish late
            const auto same = Workloads::make("SameLength", 5, seed);
            QVERIFY(average("RoundRobin", same, Metric::Turnaround, 1) > average("FCFS", same, Metric::Turnaround));
            QVERIFY(average("RoundRobin", same, Metric::Response, 1) < average("FCFS", same, Metric::Response));

            // Starvation: under priorities the unimportant one waits for everyone else
            const auto starve = Workloads::make("Starvation", 8, seed);
            int low = 0;
            for (int p = 1; p < starve.size(); ++p)
                if (starve[p].priority > starve[low].priority) low = p;
            QCOMPARE(starve[low].priority, 5);
            const State prio = finish("Priority", starve);
            for (int p = 0; p < starve.size(); ++p) QVERIFY(prio.procs[p].finish <= prio.procs[low].finish);
            // It gets no turn before the very end; with turns or a boost it runs early on
            QCOMPARE(prio.response(low, starve), prio.waited(low, starve));
            for (const QString &key : {"MLFQ", "RoundRobin"}) QVERIFY(finish(key, starve).response(low, starve) < prio.response(low, starve) / 2);
        }
    }

    void multilevelMovesDown()
    {
        const auto list = procs({{0, 12}, {1, 1}});
        auto mlfq = Schedulers::create("MLFQ", Options{2, 0});
        QCOMPARE(mlfq->quantumFor(0), 2);
        QCOMPARE(mlfq->quantumFor(2), 8);
        const QVector<Step> steps = mlfq->run(list);
        int downs = 0;
        bool boosted = false;
        for (const Step &s : steps) {
            if (s.event == Event::Expire && s.process == 0) ++downs;
            boosted = boosted || s.event == Event::Boost;
        }
        QCOMPARE(downs, 2);   // 2 ticks in queue 0, 4 in queue 1, then the rest in queue 2
        QVERIFY(!boosted);    // done before 20 ticks
        QCOMPARE(steps.last().state.procs[1].finish, 3);   // the short one runs as soon as A's quantum is up

        const State longer = mlfq->run(procs({{0, 30}, {0, 30}})).last().state;
        QCOMPARE(longer.time, 60);
    }

    void workloadsAreValid()
    {
        for (const QString &w : Workloads::keys()) {
            QVERIFY(!Workloads::about(w).isEmpty());
            for (int count : {1, 5, 10}) {
                const auto a = Workloads::make(w, count, 3), b = Workloads::make(w, count, 3);
                QCOMPARE(a.size(), count);
                for (int i = 0; i < count; ++i) {
                    QCOMPARE(a[i].name, Workloads::nameFor(i));
                    QCOMPARE(a[i].burst, b[i].burst);
                    QVERIFY(a[i].burst >= 1 && a[i].burst <= Workloads::kMaxBurst);
                    QVERIFY(a[i].arrival >= 0 && a[i].arrival <= Workloads::kMaxArrival);
                    QVERIFY(a[i].priority >= 1 && a[i].priority <= 5);
                    if (i) QVERIFY(a[i].arrival >= a[i - 1].arrival);
                }
            }
        }
        QCOMPARE(Schedulers::keys().size(), 6);
        for (const QString &key : Schedulers::keys()) {
            QVERIFY(!Schedulers::about(key).isEmpty());
            QCOMPARE(Schedulers::create(key, Options{})->key(), key);
        }
        QVERIFY(Schedulers::create("FCFS", Options{})->run({}).last().event == Event::End);
    }
};

QTEST_APPLESS_MAIN(TestSched)
#include "tst_sched.moc"
