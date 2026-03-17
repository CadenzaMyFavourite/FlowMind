#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "scheduler/profiler.hpp"
#include "scheduler/task.hpp"

namespace scheduler {

enum class SchedulingStrategy {
    Priority,
    ShortestJobFirst,
    RoundRobin
};

struct SchedulerConfig {
    SchedulingStrategy strategy = SchedulingStrategy::Priority;
    std::int64_t round_robin_quantum = 5;
    double aging_factor = 1.0;
    bool enable_priority_inheritance = true;
};

struct DispatchDecision {
    std::string task_id;
    std::int64_t run_for;
};

class TaskScheduler {
public:
    explicit TaskScheduler(SchedulerConfig config = {});

    bool add_task(const Task& task, std::string* error = nullptr);
    bool remove_task(const std::string& task_id, std::string* error = nullptr);

    void set_strategy(SchedulingStrategy strategy);
    SchedulingStrategy strategy() const { return config_.strategy; }

    void release_arrived_tasks(std::int64_t now);
    std::optional<DispatchDecision> dispatch_next(std::int64_t now);
    bool finish_time_slice(const std::string& task_id, std::int64_t now, std::int64_t ran_for);
    bool mark_completed(const std::string& task_id, std::int64_t now);

    bool all_finished() const;
    std::size_t task_count() const { return tasks_.size(); }
    std::size_t completed_count() const { return completed_tasks_; }

    const std::unordered_map<std::string, Task>& tasks() const { return tasks_; }
    const Profiler& profiler() const { return profiler_; }
    Profiler& profiler() { return profiler_; }

private:
    struct QueueEntry {
        std::string task_id;
        std::int64_t enqueued_at = 0;
        std::uint64_t version = 0;
    };

    struct PriorityCompare {
        PriorityCompare(const TaskScheduler* scheduler = nullptr, std::int64_t now = 0) : scheduler(scheduler), now(now) {}
        bool operator()(const QueueEntry& lhs, const QueueEntry& rhs) const;
        const TaskScheduler* scheduler;
        std::int64_t now;
    };

    struct DurationCompare {
        DurationCompare(const TaskScheduler* scheduler = nullptr) : scheduler(scheduler) {}
        bool operator()(const QueueEntry& lhs, const QueueEntry& rhs) const;
        const TaskScheduler* scheduler;
    };

    bool validate_task(const Task& task, std::string* error) const;
    bool would_create_cycle(const std::string& task_id, const std::vector<std::string>& dependencies);
    void enqueue_ready_task(const std::string& task_id, std::int64_t now);
    void rebuild_ready_structures(std::int64_t now);
    bool is_ready(const std::string& task_id) const;
    bool is_queue_entry_valid(const QueueEntry& entry) const;
    std::int64_t effective_priority(const std::string& task_id, std::int64_t now) const;
    std::int64_t inherited_priority(const std::string& task_id, std::unordered_set<std::string>& visiting) const;
    bool pop_ready_from_priority(std::int64_t now, QueueEntry& entry);
    bool pop_ready_from_sjf(QueueEntry& entry);
    bool pop_ready_from_rr(QueueEntry& entry);
    void on_task_completed(const std::string& task_id, std::int64_t now);

    SchedulerConfig config_;
    std::unordered_map<std::string, Task> tasks_;
    std::unordered_map<std::string, std::vector<std::string>> dependents_;
    std::unordered_map<std::string, std::size_t> unmet_dependencies_;
    std::unordered_map<std::string, std::uint64_t> queue_versions_;

    std::priority_queue<QueueEntry, std::vector<QueueEntry>, PriorityCompare> priority_queue_;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, DurationCompare> sjf_queue_;
    std::deque<QueueEntry> rr_queue_;

    std::size_t completed_tasks_ = 0;
    Profiler profiler_;
};

std::string to_string(SchedulingStrategy strategy);
std::optional<SchedulingStrategy> strategy_from_string(const std::string& value);

}  // namespace scheduler
