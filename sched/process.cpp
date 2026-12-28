#include "process.h"

#include <QRandomGenerator>
#include <algorithm>

namespace Workloads {

QStringList keys()
{
    return {"Mixed", "AllAtOnce", "Convoy", "Interactive", "SameLength", "Starvation"};
}

QString displayName(const QString &key)
{
    if (key == "Mixed") return "Mixed";
    if (key == "AllAtOnce") return "All at once";
    if (key == "Convoy") return "Convoy";
    if (key == "Interactive") return "Short and long";
    if (key == "SameLength") return "Same length";
    if (key == "Starvation") return "Starvation";
    return key;
}

QString about(const QString &key)
{
    if (key == "Mixed") return "Processes arrive over time, with all kinds of lengths and priorities";
    if (key == "AllAtOnce") return "Everyone arrives at 0: the order alone decides who waits";
    if (key == "Convoy") return "One long process arrives just before many short ones: first come, first served makes them all wait";
    if (key == "Interactive") return "Short processes keep arriving next to two long ones: good for response times";
    if (key == "SameLength") return "Everyone arrives at 0 and needs the same time: taking turns makes everyone finish late";
    if (key == "Starvation") return "An unimportant long process, and important short ones that keep coming: it may never get a turn";
    return {};
}

QString nameFor(int index)
{
    return QString(QChar('A' + index));
}

QVector<Process> make(const QString &key, int count, quint32 seed)
{
    QRandomGenerator random(seed);
    auto between = [&random](int lo, int hi) { return lo + int(random.bounded(hi - lo + 1)); };
    count = std::clamp(count, 1, kMaxProcesses);
    QVector<Process> list;
    for (int i = 0; i < count; ++i) list << Process{nameFor(i), 0, 1, 3};

    if (key == "AllAtOnce") {
        for (Process &p : list) {
            p.burst = between(1, 10);
            p.priority = between(1, 5);
        }
    } else if (key == "Convoy") {
        list[0].burst = between(12, 16);
        list[0].priority = 3;
        for (int i = 1; i < count; ++i) {
            list[i].arrival = between(1, 3);
            list[i].burst = between(1, 3);
            list[i].priority = between(1, 5);
        }
    } else if (key == "Interactive") {
        // Two long ones at the start, then short ones every few ticks
        int t = 1;
        for (int i = 0; i < count; ++i) {
            if (i < 2) {
                list[i].arrival = i;
                list[i].burst = between(9, 13);
                list[i].priority = 4;
            } else {
                list[i].arrival = t;
                list[i].burst = between(1, 2);
                list[i].priority = 2;
                t += between(2, 4);
            }
        }
    } else if (key == "SameLength") {
        for (Process &p : list) {
            p.burst = 5;
            p.priority = 3;
        }
    } else if (key == "Starvation") {
        list[0].burst = between(6, 8);
        list[0].priority = 5;
        // Important ones that arrive just as the last one ends, so the CPU is never free
        int t = 0;
        for (int i = 1; i < count; ++i) {
            list[i].arrival = t;
            list[i].burst = between(3, 5);
            list[i].priority = between(1, 2);
            t += list[i].burst;
        }
    } else {   // Mixed
        for (Process &p : list) {
            p.arrival = between(0, 2 * count);
            p.burst = between(1, 10);
            p.priority = between(1, 5);
        }
        list[int(random.bounded(count))].arrival = 0;
    }

    // In the order they arrive, named A, B, C, ...
    std::stable_sort(list.begin(), list.end(), [](const Process &a, const Process &b) { return a.arrival < b.arrival; });
    for (int i = 0; i < list.size(); ++i) list[i].name = nameFor(i);
    return list;
}

}
