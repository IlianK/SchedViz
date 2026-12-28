#pragma once
#include <QString>
#include <QStringList>
#include <QVector>

// A process: when it arrives, how many ticks of CPU it needs, and how important it is
struct Process {
    QString name;
    int arrival = 0;
    int burst = 1;
    int priority = 3;   // 1 is the most important
};

namespace Workloads {
constexpr int kMaxProcesses = 10;
constexpr int kMaxBurst = 20;
constexpr int kMaxArrival = 60;

QStringList keys();
QString displayName(const QString &key);
QString about(const QString &key);
QVector<Process> make(const QString &key, int count, quint32 seed);
QString nameFor(int index);   // A, B, C, ...
}
