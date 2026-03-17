#include "scheduler/simulation.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace scheduler {

namespace {

std::vector<std::string> split(const std::string& value, char separator) {
    std::vector<std::string> output;
    std::stringstream stream(value);
    std::string part;
    while (std::getline(stream, part, separator)) {
        if (!part.empty()) {
            output.push_back(part);
        }
    }
    return output;
}

std::vector<std::string> split_csv_row(const std::string& value) {
    std::vector<std::string> columns;
    std::stringstream stream(value);
    std::string part;
    while (std::getline(stream, part, ',')) {
        columns.push_back(part);
    }
    if (!value.empty() && value.back() == ',') {
        columns.emplace_back();
    }
    return columns;
}

std::string trim(const std::string& value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) {
        return "";
    }
    const auto stop = value.find_last_not_of(" \t\r\n");
    return value.substr(start, stop - start + 1);
}

}  // namespace

SimulationEngine::SimulationEngine(TaskScheduler scheduler, SimulationConfig config)
    : scheduler_(std::move(scheduler)), config_(config) {}

SimulationResult SimulationEngine::run() {
    std::priority_queue<WorkerEvent, std::vector<WorkerEvent>, std::greater<WorkerEvent>> events;
    std::vector<bool> worker_busy(config_.worker_count, false);
    std::int64_t now = 0;

    scheduler_.release_arrived_tasks(0);

    auto assign_work = [&](std::int64_t current_time) {
        for (std::size_t worker = 0; worker < config_.worker_count; ++worker) {
            if (worker_busy[worker]) {
                continue;
            }

            const auto decision = scheduler_.dispatch_next(current_time);
            if (!decision.has_value()) {
                continue;
            }

            worker_busy[worker] = true;
            std::size_t active_workers = 0;
            for (bool busy : worker_busy) {
                if (busy) {
                    ++active_workers;
                }
            }

            const auto runtime = adjusted_runtime(decision->run_for, active_workers);
            const auto finish_time = current_time + runtime;
            events.push(WorkerEvent{finish_time, worker, decision->task_id, decision->run_for});

            if (config_.emit_trace) {
                traces_.push_back(TaskTrace{decision->task_id, worker, current_time, finish_time, decision->run_for, false});
            }
        }
    };

    assign_work(now);
    while (!events.empty() || !scheduler_.all_finished()) {
        if (events.empty()) {
            std::int64_t next_arrival = -1;
            for (const auto& [task_id, task] : scheduler_.tasks()) {
                (void)task_id;
                if (task.state == TaskState::Waiting && (next_arrival < 0 || task.arrival_time < next_arrival)) {
                    next_arrival = task.arrival_time;
                }
            }
            if (next_arrival < 0) {
                break;
            }
            now = std::max(now, next_arrival);
            scheduler_.release_arrived_tasks(now);
            assign_work(now);
            continue;
        }

        const auto event = events.top();
        events.pop();
        now = event.finish_time;
        worker_busy[event.worker_id] = false;

        const bool completed = scheduler_.finish_time_slice(event.task_id, now, event.runtime);
        if (config_.emit_trace) {
            for (auto it = traces_.rbegin(); it != traces_.rend(); ++it) {
                if (it->task_id == event.task_id && it->worker_id == event.worker_id && !it->completed) {
                    it->completed = completed;
                    break;
                }
            }
        }

        scheduler_.release_arrived_tasks(now);
        assign_work(now);
    }

    return SimulationResult{summarize(now), traces_};
}

std::int64_t SimulationEngine::adjusted_runtime(std::int64_t runtime, std::size_t active_workers) const {
    const auto multiplier = 1.0 + static_cast<double>(active_workers > 0 ? active_workers - 1 : 0) * config_.contention_factor;
    return std::max<std::int64_t>(1, static_cast<std::int64_t>(runtime * multiplier));
}

SimulationSummary SimulationEngine::summarize(std::int64_t makespan) const {
    SimulationSummary summary;
    summary.total_tasks = scheduler_.task_count();
    summary.completed_tasks = scheduler_.completed_count();
    summary.makespan = makespan;
    summary.throughput = makespan > 0 ? static_cast<double>(summary.completed_tasks) / static_cast<double>(makespan) : 0.0;
    summary.scheduler_latency_ns = scheduler_.profiler().timing_ns("dispatch_next");
    summary.dispatch_count = scheduler_.profiler().counter("dispatches");
    summary.cycle_detection_count = scheduler_.profiler().counter("cycle_detection_runs");

    double total_completion = 0.0;
    double total_wait = 0.0;
    std::size_t measured = 0;
    for (const auto& [task_id, task] : scheduler_.tasks()) {
        (void)task_id;
        if (task.state != TaskState::Completed) {
            continue;
        }
        total_completion += static_cast<double>(task.completion_time - task.arrival_time);
        total_wait += static_cast<double>(task.ready_time - task.arrival_time);
        ++measured;
    }

    summary.average_completion_time = measured > 0 ? total_completion / static_cast<double>(measured) : 0.0;
    summary.average_wait_time = measured > 0 ? total_wait / static_cast<double>(measured) : 0.0;
    return summary;
}

std::vector<Task> load_tasks_from_csv(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("Unable to open scenario file: " + path);
    }

    std::vector<Task> tasks;
    std::string line;
    bool first_line = true;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty()) {
            continue;
        }
        if (first_line) {
            first_line = false;
            continue;
        }

        auto columns = split_csv_row(line);
        if (columns.size() < 5) {
            throw std::runtime_error("Invalid scenario row: " + line);
        }

        Task task;
        task.id = trim(columns[0]);
        task.arrival_time = std::stoll(trim(columns[1]));
        task.total_runtime = std::stoll(trim(columns[2]));
        task.remaining_runtime = task.total_runtime;
        task.priority = std::stoi(trim(columns[3]));
        task.dependencies = split(trim(columns[4]), ';');
        tasks.push_back(task);
    }
    return tasks;
}

void write_summary_csv(const std::string& path, const SimulationSummary& summary, SchedulingStrategy strategy, const SimulationConfig& config) {
    std::ofstream output(path);
    if (!output) {
        throw std::runtime_error("Unable to write summary CSV: " + path);
    }

    output << "strategy,workers,round_robin_quantum,contention_factor,total_tasks,completed_tasks,makespan,throughput,average_completion_time,average_wait_time,scheduler_latency_ns,dispatch_count,cycle_detection_count\n";
    output << to_string(strategy) << ","
           << config.worker_count << ","
           << config.round_robin_quantum << ","
           << std::fixed << std::setprecision(4) << config.contention_factor << ","
           << summary.total_tasks << ","
           << summary.completed_tasks << ","
           << summary.makespan << ","
           << summary.throughput << ","
           << summary.average_completion_time << ","
           << summary.average_wait_time << ","
           << summary.scheduler_latency_ns << ","
           << summary.dispatch_count << ","
           << summary.cycle_detection_count << "\n";
}

void write_trace_csv(const std::string& path, const std::vector<TaskTrace>& traces) {
    std::ofstream output(path);
    if (!output) {
        throw std::runtime_error("Unable to write trace CSV: " + path);
    }

    output << "task_id,worker_id,start_time,finish_time,runtime,completed\n";
    for (const auto& trace : traces) {
        output << trace.task_id << ","
               << trace.worker_id << ","
               << trace.start_time << ","
               << trace.finish_time << ","
               << trace.runtime << ","
               << (trace.completed ? 1 : 0) << "\n";
    }
}

}  // namespace scheduler
