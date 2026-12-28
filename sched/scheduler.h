#pragma once
#include "process.h"

#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>

enum class Where { Arriving, Ready, Running, Done };

struct ProcessState {
    Where where = Where::Arriving;
    int remaining = 0;   // ticks still to run
    int level = 0;       // queue, in a multilevel feedback queue
    int used = 0;        // ticks run in the current quantum
    int firstRun = -1;   // tick it first ran
    int finish = -1;     // tick it was done
};

// The CPU from start to end: one piece per process run, or per context switch
struct Slice {
    int start = 0;
    int end = 0;
    int process = -1;   // kSwitch for a context switch
};
constexpr int kSwitch = -2;

// What a measure looks at: lower is better for all of them
enum class Metric { Waiting, Turnaround, Response, LongestWait };
QString metricName(Metric m);

struct State {
    int time = 0;
    QVector<ProcessState> procs;
    QVector<QVector<int>> queues;   // the ready queue(s), front first
    int running = -1;
    int switching = 0;   // ticks of context switch left before the running process runs
    int lastRan = -1;    // whose registers are in the CPU
    int switches = 0;
    int busy = 0;        // ticks a process ran
    QVector<Slice> cpu;

    int waited(int p, const QVector<Process> &list) const;   // so far, or in all once done
    int turnaround(int p, const QVector<Process> &list) const;
    int response(int p, const QVector<Process> &list) const;
    bool allDone() const;
    // The average (or the most) over all processes, counting the waiting so far for the unfinished ones
    double measure(Metric m, const QVector<Process> &list) const;
};

enum class Event { Start, Arrive, Finish, Boost, Expire, Preempt, Dispatch, Run, Switch, Idle, End };

struct Step {
    State state;
    Event event = Event::Start;
    int process = -1;
    int other = -1;   // the process it preempted, or that it was compared with
    int line = -1;    // pseudocode line
    QString title;    // "B arrives"
    QString note;     // why
};

struct Options {
    int quantum = 3;
    int switchCost = 0;   // ticks lost on every switch to another process
};

class Scheduler
{
public:
    explicit Scheduler(const Options &options);
    virtual ~Scheduler() = default;

    virtual QString key() const = 0;
    virtual QStringList pseudocode() const = 0;
    virtual QString queueTitle(int level) const;   // "Ready queue"
    virtual int levels() const { return 1; }
    virtual int quantumFor(int level) const;       // 0: runs until done or preempted
    virtual bool usesPriority() const { return false; }
    static constexpr int kBoostEvery = 20;

    QVector<Step> run(const QVector<Process> &processes);
    const Options &options() const { return o; }

protected:
    Options o;
    const QVector<Process> *list = nullptr;

    // Ready queues are kept in the order the scheduler picks from them
    virtual bool sorted() const { return false; }
    virtual int sortKey(const State &s, int p) const;
    // Should the front of the ready queue take the CPU from the running process?
    virtual bool preempts(const State &s, int front, int running) const;
    virtual QString preemptReason(const State &s, int front, int running) const;
    virtual int boostEvery() const { return 0; }
    virtual void expired(State &s, int p) const;   // the quantum is over: where it goes
    virtual int lineFor(Event e) const = 0;
    virtual QString joinText(int level, bool back) const;

    void enqueue(State &s, int p) const;
    int front(const State &s) const;   // -1 if every queue is empty
};

namespace Schedulers {
QStringList keys();
QString displayName(const QString &key);
QString about(const QString &key);
std::unique_ptr<Scheduler> create(const QString &key, const Options &options);
}
