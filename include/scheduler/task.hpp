#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace scheduler {

enum class TaskState {
    Waiting,
    Ready,
    Running,
    Completed,
    Cancelled
};

struct Task {
    std::string id;
    int priority = 0;
    std::int64_t arrival_time = 0;
    std::int64_t total_runtime = 0;
    std::int64_t remaining_runtime = 0;
    std::vector<std::string> dependencies;
    TaskState state = TaskState::Waiting;
    std::int64_t ready_time = -1;
    std::int64_t completion_time = -1;
};

}  // namespace scheduler
