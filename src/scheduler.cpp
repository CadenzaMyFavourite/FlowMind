#include "scheduler/scheduler.hpp"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace scheduler {

std::uint64_t Profiler::counter(const std::string& name) const {
    const auto it = counters_.find(name);
    return it == counters_.end() ? 0 : it->second;
}

std::uint64_t Profiler::timing_ns(const std::string& name) const {
    const auto it = timings_ns_.find(name);
    return it == timings_ns_.end() ? 0 : it->second;
}

ScopedTimer::ScopedTimer(Profiler& profiler, std::string metric_name)
    : profiler_(profiler), metric_name_(std::move(metric_name)), start_(std::chrono::steady_clock::now()) {}

ScopedTimer::~ScopedTimer() {
    const auto stop = std::chrono::steady_clock::now();
    const auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start_).count();
    profiler_.add_timing_ns(metric_name_, static_cast<std::uint64_t>(duration));
}

TaskScheduler::TaskScheduler(SchedulerConfig config)
    : config_(config),
      priority_queue_(PriorityCompare(this, 0)),
      sjf_queue_(DurationCompare(this)) {}

bool TaskScheduler::PriorityCompare::operator()(const QueueEntry& lhs, const QueueEntry& rhs) const {
    const auto lhs_priority = scheduler->effective_priority(lhs.task_id, now);
    const auto rhs_priority = scheduler->effective_priority(rhs.task_id, now);
    if (lhs_priority == rhs_priority) {
        return lhs.enqueued_at > rhs.enqueued_at;
    }
    return lhs_priority < rhs_priority;
}

bool TaskScheduler::DurationCompare::operator()(const QueueEntry& lhs, const QueueEntry& rhs) const {
    const auto& lhs_task = scheduler->tasks_.at(lhs.task_id);
    const auto& rhs_task = scheduler->tasks_.at(rhs.task_id);
    if (lhs_task.remaining_runtime == rhs_task.remaining_runtime) {
        return lhs.enqueued_at > rhs.enqueued_at;
    }
    return lhs_task.remaining_runtime > rhs_task.remaining_runtime;
}

bool TaskScheduler::validate_task(const Task& task, std::string* error) const {
    if (task.id.empty()) {
        if (error != nullptr) {
            *error = "Task id must not be empty";
        }
        return false;
    }
    if (tasks_.count(task.id) > 0) {
        if (error != nullptr) {
            *error = "Task already exists: " + task.id;
        }
        return false;
    }
    if (task.total_runtime <= 0) {
        if (error != nullptr) {
            *error = "Task runtime must be positive";
        }
        return false;
    }
    for (const auto& dependency : task.dependencies) {
        if (tasks_.count(dependency) == 0) {
            if (error != nullptr) {
                *error = "Unknown dependency '" + dependency + "' for task '" + task.id + "'";
            }
            return false;
        }
        if (dependency == task.id) {
            if (error != nullptr) {
                *error = "Task cannot depend on itself: " + task.id;
            }
            return false;
        }
    }
    return true;
}

bool TaskScheduler::would_create_cycle(const std::string& task_id, const std::vector<std::string>& dependencies) {
    for (const auto& dependency : dependencies) {
        profiler_.increment("cycle_detection_runs");
        std::unordered_set<std::string> visited;
        std::vector<std::string> stack{dependency};
        while (!stack.empty()) {
            const auto current = stack.back();
            stack.pop_back();
            if (!visited.insert(current).second) {
                continue;
            }
            if (current == task_id) {
                return true;
            }
            const auto it = dependents_.find(current);
            if (it == dependents_.end()) {
                continue;
            }
            for (const auto& next : it->second) {
                stack.push_back(next);
            }
        }
    }
    return false;
}

bool TaskScheduler::add_task(const Task& input_task, std::string* error) {
    Task task = input_task;
    if (!validate_task(task, error)) {
        return false;
    }
    if (would_create_cycle(task.id, task.dependencies)) {
        if (error != nullptr) {
            *error = "Cyclic dependency detected while adding task: " + task.id;
        }
        return false;
    }

    task.remaining_runtime = task.total_runtime;
    task.state = TaskState::Waiting;
    task.ready_time = -1;
    task.completion_time = -1;

    tasks_.emplace(task.id, task);
    unmet_dependencies_[task.id] = task.dependencies.size();
    queue_versions_[task.id] = 0;

    for (const auto& dependency : task.dependencies) {
        dependents_[dependency].push_back(task.id);
    }

    if (task.dependencies.empty() && task.arrival_time <= 0) {
        enqueue_ready_task(task.id, 0);
    }
    profiler_.increment("tasks_added");
    return true;
}

bool TaskScheduler::remove_task(const std::string& task_id, std::string* error) {
    const auto it = tasks_.find(task_id);
    if (it == tasks_.end()) {
        if (error != nullptr) {
            *error = "Unknown task: " + task_id;
        }
        return false;
    }
    if (it->second.state == TaskState::Running) {
        if (error != nullptr) {
            *error = "Cannot remove running task: " + task_id;
        }
        return false;
    }

    for (const auto& dependency : it->second.dependencies) {
        auto& children = dependents_[dependency];
        children.erase(std::remove(children.begin(), children.end(), task_id), children.end());
    }
    const auto child_it = dependents_.find(task_id);
    if (child_it != dependents_.end()) {
        for (const auto& child : child_it->second) {
            if (tasks_.count(child) > 0 && unmet_dependencies_[child] > 0) {
                --unmet_dependencies_[child];
            }
        }
        dependents_.erase(child_it);
    }

    queue_versions_[task_id] += 1;
    tasks_.erase(it);
    unmet_dependencies_.erase(task_id);
    queue_versions_.erase(task_id);
    profiler_.increment("tasks_removed");
    rebuild_ready_structures(0);
    return true;
}

void TaskScheduler::set_strategy(SchedulingStrategy strategy) {
    config_.strategy = strategy;
    rebuild_ready_structures(0);
}

void TaskScheduler::release_arrived_tasks(std::int64_t now) {
    for (auto& [task_id, task] : tasks_) {
        if (task.state == TaskState::Waiting && task.arrival_time <= now && unmet_dependencies_[task_id] == 0) {
            enqueue_ready_task(task_id, now);
        }
    }
}

std::optional<DispatchDecision> TaskScheduler::dispatch_next(std::int64_t now) {
    release_arrived_tasks(now);
    ScopedTimer timer(profiler_, "dispatch_next");

    QueueEntry entry;
    bool found = false;
    switch (config_.strategy) {
        case SchedulingStrategy::Priority:
            found = pop_ready_from_priority(now, entry);
            break;
        case SchedulingStrategy::ShortestJobFirst:
            found = pop_ready_from_sjf(entry);
            break;
        case SchedulingStrategy::RoundRobin:
            found = pop_ready_from_rr(entry);
            break;
    }

    if (!found) {
        return std::nullopt;
    }

    auto& task = tasks_.at(entry.task_id);
    task.state = TaskState::Running;
    profiler_.increment("dispatches");

    const auto slice = config_.strategy == SchedulingStrategy::RoundRobin
        ? std::min(task.remaining_runtime, config_.round_robin_quantum)
        : task.remaining_runtime;
    return DispatchDecision{task.id, slice};
}

bool TaskScheduler::finish_time_slice(const std::string& task_id, std::int64_t now, std::int64_t ran_for) {
    auto it = tasks_.find(task_id);
    if (it == tasks_.end()) {
        return false;
    }

    auto& task = it->second;
    if (task.state != TaskState::Running || ran_for <= 0 || ran_for > task.remaining_runtime) {
        return false;
    }

    task.remaining_runtime -= ran_for;
    if (task.remaining_runtime == 0) {
        return mark_completed(task_id, now);
    }

    task.state = TaskState::Ready;
    enqueue_ready_task(task_id, now);
    return true;
}

bool TaskScheduler::mark_completed(const std::string& task_id, std::int64_t now) {
    auto it = tasks_.find(task_id);
    if (it == tasks_.end()) {
        return false;
    }

    auto& task = it->second;
    task.state = TaskState::Completed;
    task.remaining_runtime = 0;
    task.completion_time = now;
    ++completed_tasks_;
    profiler_.increment("tasks_completed");
    on_task_completed(task_id, now);
    return true;
}

bool TaskScheduler::all_finished() const {
    return completed_tasks_ == tasks_.size();
}

void TaskScheduler::enqueue_ready_task(const std::string& task_id, std::int64_t now) {
    auto& task = tasks_.at(task_id);
    if (task.state == TaskState::Completed || task.state == TaskState::Cancelled) {
        return;
    }
    task.state = TaskState::Ready;
    if (task.ready_time < 0) {
        task.ready_time = now;
    }
    QueueEntry entry{task_id, now, ++queue_versions_[task_id]};
    priority_queue_.push(entry);
    sjf_queue_.push(entry);
    rr_queue_.push_back(entry);
}

void TaskScheduler::rebuild_ready_structures(std::int64_t now) {
    priority_queue_ = std::priority_queue<QueueEntry, std::vector<QueueEntry>, PriorityCompare>(PriorityCompare(this, now));
    sjf_queue_ = std::priority_queue<QueueEntry, std::vector<QueueEntry>, DurationCompare>(DurationCompare(this));
    rr_queue_.clear();

    for (const auto& [task_id, task] : tasks_) {
        if (task.state == TaskState::Ready) {
            QueueEntry entry{task_id, task.ready_time < 0 ? now : task.ready_time, queue_versions_[task_id]};
            priority_queue_.push(entry);
            sjf_queue_.push(entry);
            rr_queue_.push_back(entry);
        }
    }
}

bool TaskScheduler::is_ready(const std::string& task_id) const {
    const auto task_it = tasks_.find(task_id);
    return task_it != tasks_.end() && task_it->second.state == TaskState::Ready && unmet_dependencies_.at(task_id) == 0;
}

bool TaskScheduler::is_queue_entry_valid(const QueueEntry& entry) const {
    const auto version_it = queue_versions_.find(entry.task_id);
    if (version_it == queue_versions_.end() || version_it->second != entry.version) {
        return false;
    }
    return is_ready(entry.task_id);
}

std::int64_t TaskScheduler::effective_priority(const std::string& task_id, std::int64_t now) const {
    const auto& task = tasks_.at(task_id);
    const auto waited = task.ready_time >= 0 ? std::max<std::int64_t>(0, now - task.ready_time) : 0;
    const auto aging_boost = static_cast<std::int64_t>(static_cast<double>(waited) * config_.aging_factor);
    if (!config_.enable_priority_inheritance) {
        return static_cast<std::int64_t>(task.priority) + aging_boost;
    }

    std::unordered_set<std::string> visiting;
    const auto inherited = inherited_priority(task_id, visiting);
    return std::max<std::int64_t>(task.priority, inherited) + aging_boost;
}

std::int64_t TaskScheduler::inherited_priority(const std::string& task_id, std::unordered_set<std::string>& visiting) const {
    if (!visiting.insert(task_id).second) {
        return tasks_.at(task_id).priority;
    }

    std::int64_t result = tasks_.at(task_id).priority;
    const auto it = dependents_.find(task_id);
    if (it != dependents_.end()) {
        for (const auto& dependent : it->second) {
            const auto dependent_it = tasks_.find(dependent);
            if (dependent_it == tasks_.end() || dependent_it->second.state == TaskState::Completed) {
                continue;
            }
            result = std::max(result, inherited_priority(dependent, visiting));
        }
    }

    visiting.erase(task_id);
    return result;
}

bool TaskScheduler::pop_ready_from_priority(std::int64_t now, QueueEntry& entry) {
    rebuild_ready_structures(now);
    while (!priority_queue_.empty()) {
        auto candidate = priority_queue_.top();
        priority_queue_.pop();
        if (is_queue_entry_valid(candidate)) {
            entry = candidate;
            return true;
        }
    }
    return false;
}

bool TaskScheduler::pop_ready_from_sjf(QueueEntry& entry) {
    while (!sjf_queue_.empty()) {
        auto candidate = sjf_queue_.top();
        sjf_queue_.pop();
        if (is_queue_entry_valid(candidate)) {
            entry = candidate;
            return true;
        }
    }
    return false;
}

bool TaskScheduler::pop_ready_from_rr(QueueEntry& entry) {
    while (!rr_queue_.empty()) {
        auto candidate = rr_queue_.front();
        rr_queue_.pop_front();
        if (is_queue_entry_valid(candidate)) {
            entry = candidate;
            return true;
        }
    }
    return false;
}

void TaskScheduler::on_task_completed(const std::string& task_id, std::int64_t now) {
    const auto it = dependents_.find(task_id);
    if (it == dependents_.end()) {
        return;
    }

    for (const auto& dependent : it->second) {
        if (unmet_dependencies_[dependent] > 0) {
            --unmet_dependencies_[dependent];
        }
        auto& task = tasks_.at(dependent);
        if (task.state == TaskState::Waiting && task.arrival_time <= now && unmet_dependencies_[dependent] == 0) {
            enqueue_ready_task(dependent, now);
        }
    }
}

std::string to_string(SchedulingStrategy strategy) {
    switch (strategy) {
        case SchedulingStrategy::Priority:
            return "priority";
        case SchedulingStrategy::ShortestJobFirst:
            return "sjf";
        case SchedulingStrategy::RoundRobin:
            return "round_robin";
    }
    throw std::invalid_argument("Unknown scheduling strategy");
}

std::optional<SchedulingStrategy> strategy_from_string(const std::string& value) {
    if (value == "priority") {
        return SchedulingStrategy::Priority;
    }
    if (value == "sjf") {
        return SchedulingStrategy::ShortestJobFirst;
    }
    if (value == "rr" || value == "round_robin") {
        return SchedulingStrategy::RoundRobin;
    }
    return std::nullopt;
}

}  // namespace scheduler
