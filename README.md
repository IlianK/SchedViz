# SchedViz

A desktop app (Qt Widgets, C++17) that shows how an operating system decides which process gets the CPU. Processes arrive, wait in the ready queue, run, and finish, one event at a time: you see who is waiting, who has the CPU and why, and a timeline of everything so far. Six schedulers can run the same processes side by side, ranked by how long the processes had to wait.

![Round Robin: D has used up its quantum of 3 ticks and goes to the back of the queue](docs/images/round-robin.png)


## Schedulers

| Scheduler | Picks | Takes the CPU away? |
|---|---|---|
| **First Come, First Served** | The process that arrived first | No |
| **Shortest Job First** | The shortest process | No: once it runs, it runs until it is done |
| **Shortest Time Left** | The process with the least time left | Yes, when one with less time left arrives |
| **Round Robin** | The front of the queue | Yes, after one quantum: back to the end of the queue |
| **Priority** | The most important process (priority 1 first) | Yes, when a more important one arrives |
| **Multilevel Feedback** | The front of the highest of three queues | Yes, after its quantum (one queue down, with a quantum twice as long), or when a higher queue has a process. Every 20 ticks everyone moves back to the top |

The multilevel feedback queue follows the rules in "Operating Systems: Three Easy Pieces" (Arpaci-Dusseau). It doesn't know how long a process is: short processes finish while still in the top queue, and long ones sink to the bottom.

![Multilevel feedback: the long processes A and B have sunk to queue 1, so the short ones that arrive get the CPU first](docs/images/mlfq.png)

## Build and run

Requires CMake and Qt 6 (Widgets), tested with Qt 6.4. The code is also written for Qt 5.15, but not tested with it. On Ubuntu / Pop!_OS:

```bash
sudo apt install cmake g++ qt6-base-dev
```

```bash
cmake -S . -B build/Release -DCMAKE_BUILD_TYPE=Release
cmake --build build/Release -j
./build/Release/SchedViz
```

## Using it

### Processes

Pick a **workload** and **how many** processes in the toolbar; **New** makes another set of the same kind.

| Workload | Processes | What it shows |
|---|---|---|
| **Mixed** | Arrive over time, all kinds of lengths and priorities | Everyday behaviour |
| **All at once** | Everyone arrives at 0 | The order alone decides who waits: shortest first is best |
| **Convoy** | One long process, then many short ones right after it | The short ones wait behind the long one, unless the scheduler can take the CPU away |
| **Short and long** | Two long processes, and short ones that keep arriving | Response time: how soon a new process first runs |
| **Same length** | Everyone arrives at 0 and needs the same time | Taking turns makes everyone finish late |
| **Starvation** | One unimportant long process, and important short ones that keep arriving | Under priorities the long one gets no turn until the very end |

Under **Add a process** in the sidebar you can add your own (up to 10): when it arrives, how many ticks it needs, and its priority. **Remove last** takes the last one away again.

### Running

**Play** runs the scheduler, **Step** goes one event at a time, **To the end** jumps to the end. Each step is one event, or one tick of work. The panel at the top says what happened and why.

At the top of the view, processes move from **Arriving** into the ready queue, onto the **CPU**, and into **Done**. Each one shows how many ticks it still needs, and a bar of how much of its work is done. The dots under the CPU count the ticks of the quantum the running process has used. Rings show what just happened:

| Ring | Meaning |
|---|---|
| Yellow | Arrives |
| Blue | Gets the CPU |
| Orange | Loses the CPU: its time is up, or someone takes it over |
| Green | Done |

Below is the timeline. The top row shows who had the CPU; hatched pieces are context switches. Each process has a row: a thin bar while it waits, a full one while it runs, and a triangle where it arrives. Click or drag on the timeline to jump to any tick.

![Priority with the starvation workload: A arrives first but gets no turn until every important process is done](docs/images/starvation.png)

### Settings

**Quantum** is how long a process may run before the next one gets its turn: in Round Robin, and in the top queue of the multilevel feedback queue. **Switch** is how many ticks the CPU loses whenever it switches to another process. A short quantum gives quick responses, but with a cost per switch much of the time goes to switching:

![Round Robin with a quantum of 1 tick and a switch cost of 1 tick: the CPU spends half of its time switching](docs/images/switches.png)

### Measures

| Measure | What it is |
|---|---|
| **Waiting** | Ticks a process was ready but didn't run |
| **Turnaround** | Ticks from arriving to being done |
| **Response** | Ticks from arriving to running for the first time |

While the scheduler runs, the numbers count what has happened so far: processes that aren't done yet count with their waiting so far. At the end they are the averages over all processes.

### Compare all

**Compare all** runs every scheduler on the same processes, one tick at a time, with a chart of the chosen measure. When all are done they are ranked by **Winner by**: average waiting, turnaround or response, or the longest wait of any single process, which shows starvation.

![Compare all with the convoy workload: shortest time left waits 2.8 ticks on average, first come first served 13.4](docs/images/compare-all.png)

## Tests

```bash
ctest --test-dir build/Release --output-on-failure
```

They check the textbook examples from *Operating System Concepts* and run every scheduler on every workload: each process gets exactly the time it needs, and the numbers add up. They also check that each workload shows its point. A second test clicks through the window to make sure that it doesn't crash.

## Adding a scheduler

1. Subclass `Scheduler` in `sched/scheduler.cpp`. The simulation is shared; a scheduler only says how it orders the ready queue (`sorted()` and `sortKey()`), when the front of the queue takes the CPU away (`preempts()`), how long a process may run (`quantumFor()`), and where a process goes when its quantum is up (`expired()`). Add its pseudocode and which line each event belongs to (`lineFor()`).
2. Register it with a key, display name and description in the `Schedulers` namespace at the end of the file. The sidebar, Compare all and most tests pick it up automatically.
3. Add its key to the count in the `workloadsAreValid` test (`tests/tst_sched.cpp`).

## License

SchedViz is free software, licensed under the
[GNU General Public License v3.0](LICENSE). You may use, change and share it;
if you distribute a program based on it, that program must also be released
under the GPLv3 with its source code.
