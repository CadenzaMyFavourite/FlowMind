# High-Performance Task Scheduler / Simulation Engine

This project provides a modular task scheduling and discrete-event simulation engine built in C++ with Python helpers for benchmarking and visualization. It supports priority scheduling, shortest-job-first, and round-robin execution while modeling dependencies, dynamic arrivals, resource contention, starvation mitigation, and profiling hooks.

## Project Structure

```text
.
|-- CMakeLists.txt
|-- include/scheduler/
|   |-- profiler.hpp
|   |-- scheduler.hpp
|   |-- simulation.hpp
|   `-- task.hpp
|-- src/
|   |-- main.cpp
|   |-- scheduler.cpp
|   `-- simulation.cpp
|-- tests/
|   `-- test_scheduler.cpp
|-- benchmarks/
|   |-- sample_results.csv
|   `-- sample_scenario.csv
`-- python/
    |-- run_benchmarks.py
    `-- visualize_benchmarks.py
```

## Features

- Priority scheduling with a heap-backed ready queue.
- Shortest Job First scheduling with a runtime-ordered heap.
- Round Robin scheduling with configurable quantum.
- DAG-based dependency management using adjacency lists and dependency counters.
- Dynamic task insertion and removal with cycle detection.
- Aging-based starvation mitigation and dependency-aware priority inheritance.
- Discrete-event simulation for configurable worker counts and contention.
- Profiling counters and timing hooks for dispatch latency and scheduler activity.
- Unit tests for correctness, invalid inputs, large dependency graphs, and concurrency scenarios.

## Complexity

| Operation | Data structures | Time complexity | Space complexity |
|---|---|---:|---:|
| Insert task | Hash maps + adjacency list | `O(V + E)` worst case due to cycle detection | `O(1)` incremental, `O(V + E)` total |
| Remove task | Hash maps + adjacency list | `O(out_degree + in_degree)` | `O(1)` incremental |
| Dispatch next (Priority / SJF) | Heap + lazy invalidation | `O(log N)` average | `O(N)` |
| Dispatch next (Round Robin) | Deque | `O(1)` average | `O(N)` |
| Complete task | Hash maps + adjacency list | `O(out_degree)` | `O(1)` |
| Simulation event step | Priority queue of worker events | `O(log W + log N)` | `O(W + N)` |

`V` is the number of tasks, `E` is the number of dependency edges, `N` is the number of ready tasks, and `W` is the number of workers.

## Build

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Run

```bash
./build/scheduler_sim --scenario benchmarks/sample_scenario.csv --strategy priority --workers 4 --summary-out benchmarks/out.csv --trace-out benchmarks/trace.csv
```

CLI options:

- `--strategy priority|sjf|rr`
- `--workers <count>`
- `--quantum <time-slice>` for Round Robin
- `--contention <factor>` to model runtime slowdown under high load
- `--summary-out <csv>` to export run metrics
- `--trace-out <csv>` to export per-slice execution traces

Scenario CSV format:

```csv
id,arrival_time,total_runtime,priority,dependencies
task_a,0,5,10,
task_b,1,2,8,task_a
task_c,1,4,4,task_a
```

Dependencies are separated with `;`.

## Benchmarking and Visualization

```bash
python python/run_benchmarks.py --binary build/scheduler_sim
python python/visualize_benchmarks.py --input benchmarks/generated/benchmark_results.csv
```

Python dependencies:

```bash
pip install pandas matplotlib
```

## Design Notes

- The scheduler stores tasks in hash maps for fast lookup and mutation.
- Dependency edges are modeled as adjacency lists with unmet-dependency counters, which allows `O(out_degree)` wake-up on completion.
- Priority inversion is mitigated by propagating effective priority across dependency chains.
- Starvation is mitigated by aging as ready tasks wait.
- The simulation engine uses discrete events rather than OS threads so large workloads can be benchmarked deterministically and efficiently.

## Testing Coverage

- Dependency ordering and completion propagation.
- Cycle and invalid input rejection.
- Round Robin quantum enforcement.
- SJF selection correctness.
- Simulation under contention and multi-worker load.
- Large chained graphs to validate scale handling.
