#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "scheduler/simulation.hpp"

namespace {

void expect(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test_dependencies_and_completion() {
    scheduler::TaskScheduler scheduler;
    std::string error;
    expect(scheduler.add_task({"root", 1, 0, 5, 5, {}}, &error), error);
    expect(scheduler.add_task({"child", 10, 0, 2, 2, {"root"}}, &error), error);

    auto first = scheduler.dispatch_next(0);
    expect(first.has_value(), "Expected ready root task");
    expect(first->task_id == "root", "Root should dispatch first");
    expect(scheduler.finish_time_slice("root", 5, 5), "Root should complete");

    auto second = scheduler.dispatch_next(5);
    expect(second.has_value(), "Child should become ready after dependency completes");
    expect(second->task_id == "child", "Child should dispatch after root");
}

void test_self_cycle_rejected() {
    scheduler::TaskScheduler scheduler;
    std::string error;
    expect(!scheduler.add_task({"bad", 1, 0, 3, 3, {"bad"}}, &error), "Self cycle should be rejected");
}

void test_round_robin_preemption() {
    scheduler::SchedulerConfig config;
    config.strategy = scheduler::SchedulingStrategy::RoundRobin;
    config.round_robin_quantum = 2;
    scheduler::TaskScheduler scheduler(config);
    std::string error;
    expect(scheduler.add_task({"t1", 1, 0, 5, 5, {}}, &error), error);

    auto first = scheduler.dispatch_next(0);
    expect(first.has_value() && first->run_for == 2, "Round robin should use configured quantum");
    expect(scheduler.finish_time_slice("t1", 2, 2), "Slice should finish");
    expect(scheduler.tasks().at("t1").remaining_runtime == 3, "Remaining runtime should be updated");
}

void test_sjf_prefers_short_task() {
    scheduler::SchedulerConfig config;
    config.strategy = scheduler::SchedulingStrategy::ShortestJobFirst;
    scheduler::TaskScheduler scheduler(config);
    std::string error;
    expect(scheduler.add_task({"long", 1, 0, 10, 10, {}}, &error), error);
    expect(scheduler.add_task({"short", 1, 0, 1, 1, {}}, &error), error);

    auto first = scheduler.dispatch_next(0);
    expect(first.has_value() && first->task_id == "short", "SJF should select shortest job");
}

void test_dynamic_removal() {
    scheduler::TaskScheduler scheduler;
    std::string error;
    expect(scheduler.add_task({"root", 1, 0, 5, 5, {}}, &error), error);
    expect(scheduler.add_task({"dependent", 1, 0, 2, 2, {"root"}}, &error), error);
    expect(scheduler.remove_task("root", &error), error);
    expect(scheduler.dispatch_next(0).has_value(), "Dependent should become ready after root removal");
}

void test_simulation_with_contention() {
    scheduler::SchedulerConfig scheduler_config;
    scheduler_config.strategy = scheduler::SchedulingStrategy::Priority;
    scheduler::TaskScheduler scheduler(scheduler_config);
    std::string error;
    expect(scheduler.add_task({"t1", 2, 0, 4, 4, {}}, &error), error);
    expect(scheduler.add_task({"t2", 1, 0, 4, 4, {}}, &error), error);
    expect(scheduler.add_task({"t3", 3, 1, 2, 2, {"t1"}}, &error), error);

    scheduler::SimulationConfig config;
    config.worker_count = 2;
    config.contention_factor = 0.25;
    scheduler::SimulationEngine engine(std::move(scheduler), config);
    const auto result = engine.run();

    expect(result.summary.completed_tasks == 3, "Simulation should complete all tasks");
    expect(result.summary.makespan >= 6, "Contention and dependencies should extend makespan");
}

void test_large_graph() {
    scheduler::TaskScheduler scheduler;
    std::string error;
    const int task_count = 250;
    for (int index = 0; index < task_count; ++index) {
        scheduler::Task task;
        task.id = "node_" + std::to_string(index);
        task.priority = index % 7;
        task.arrival_time = 0;
        task.total_runtime = 1;
        task.remaining_runtime = 1;
        if (index > 0) {
            task.dependencies.push_back("node_" + std::to_string(index - 1));
        }
        expect(scheduler.add_task(task, &error), error);
    }

    scheduler::SimulationConfig config;
    config.worker_count = 8;
    scheduler::SimulationEngine engine(std::move(scheduler), config);
    const auto result = engine.run();
    expect(result.summary.completed_tasks == static_cast<std::size_t>(task_count), "Large graph should complete");
}

}  // namespace

int main() {
    try {
        test_dependencies_and_completion();
        test_self_cycle_rejected();
        test_round_robin_preemption();
        test_sjf_prefers_short_task();
        test_dynamic_removal();
        test_simulation_with_contention();
        test_large_graph();
        std::cout << "All scheduler tests passed.\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "Test failure: " << error.what() << "\n";
        return EXIT_FAILURE;
    }
}
