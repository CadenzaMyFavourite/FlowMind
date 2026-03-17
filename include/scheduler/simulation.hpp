#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "scheduler/scheduler.hpp"

namespace scheduler {

struct SimulationConfig {
    std::size_t worker_count = 4;
    std::int64_t round_robin_quantum = 5;
    double contention_factor = 0.15;
    bool emit_trace = false;
};

struct TaskTrace {
    std::string task_id;
    std::size_t worker_id = 0;
    std::int64_t start_time = 0;
    std::int64_t finish_time = 0;
    std::int64_t runtime = 0;
    bool completed = false;
};

struct SimulationSummary {
    std::size_t total_tasks = 0;
    std::size_t completed_tasks = 0;
    std::int64_t makespan = 0;
    double throughput = 0.0;
    double average_completion_time = 0.0;
    double average_wait_time = 0.0;
    std::uint64_t scheduler_latency_ns = 0;
    std::uint64_t dispatch_count = 0;
    std::uint64_t cycle_detection_count = 0;
};

struct SimulationResult {
    SimulationSummary summary;
    std::vector<TaskTrace> traces;
};

class SimulationEngine {
public:
    SimulationEngine(TaskScheduler scheduler, SimulationConfig config);
    SimulationResult run();

private:
    struct WorkerEvent {
        std::int64_t finish_time = 0;
        std::size_t worker_id = 0;
        std::string task_id;
        std::int64_t runtime = 0;

        bool operator>(const WorkerEvent& other) const {
            return finish_time > other.finish_time;
        }
    };

    std::int64_t adjusted_runtime(std::int64_t runtime, std::size_t active_workers) const;
    SimulationSummary summarize(std::int64_t makespan) const;

    TaskScheduler scheduler_;
    SimulationConfig config_;
    std::vector<TaskTrace> traces_;
};

std::vector<Task> load_tasks_from_csv(const std::string& path);
void write_summary_csv(const std::string& path, const SimulationSummary& summary, SchedulingStrategy strategy, const SimulationConfig& config);
void write_trace_csv(const std::string& path, const std::vector<TaskTrace>& traces);

}  // namespace scheduler
