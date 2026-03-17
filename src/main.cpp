#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

#include "scheduler/simulation.hpp"

namespace {

void print_usage() {
    std::cout
        << "Usage: scheduler_sim --scenario <file> [--strategy priority|sjf|rr] [--workers N]\n"
        << "                     [--quantum N] [--contention F] [--summary-out file] [--trace-out file]\n";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        std::string scenario_path;
        std::string summary_out;
        std::string trace_out;
        auto strategy = scheduler::SchedulingStrategy::Priority;
        scheduler::SimulationConfig simulation_config;
        scheduler::SchedulerConfig scheduler_config;

        for (int index = 1; index < argc; ++index) {
            const std::string arg = argv[index];
            auto next_value = [&](const std::string& name) -> std::string {
                if (index + 1 >= argc) {
                    throw std::runtime_error("Missing value for " + name);
                }
                return argv[++index];
            };

            if (arg == "--scenario") {
                scenario_path = next_value(arg);
            } else if (arg == "--strategy") {
                const auto parsed = scheduler::strategy_from_string(next_value(arg));
                if (!parsed.has_value()) {
                    throw std::runtime_error("Unknown strategy");
                }
                strategy = *parsed;
            } else if (arg == "--workers") {
                simulation_config.worker_count = static_cast<std::size_t>(std::stoull(next_value(arg)));
            } else if (arg == "--quantum") {
                simulation_config.round_robin_quantum = std::stoll(next_value(arg));
            } else if (arg == "--contention") {
                simulation_config.contention_factor = std::stod(next_value(arg));
            } else if (arg == "--summary-out") {
                summary_out = next_value(arg);
            } else if (arg == "--trace-out") {
                trace_out = next_value(arg);
                simulation_config.emit_trace = true;
            } else if (arg == "--help" || arg == "-h") {
                print_usage();
                return 0;
            } else {
                throw std::runtime_error("Unknown argument: " + arg);
            }
        }

        if (scenario_path.empty()) {
            print_usage();
            return 1;
        }

        scheduler_config.strategy = strategy;
        scheduler_config.round_robin_quantum = simulation_config.round_robin_quantum;
        scheduler::TaskScheduler scheduler(scheduler_config);

        for (const auto& task : scheduler::load_tasks_from_csv(scenario_path)) {
            std::string error;
            if (!scheduler.add_task(task, &error)) {
                throw std::runtime_error(error);
            }
        }

        scheduler::SimulationEngine engine(std::move(scheduler), simulation_config);
        const auto result = engine.run();

        std::cout << "Strategy: " << scheduler::to_string(strategy) << "\n";
        std::cout << "Tasks completed: " << result.summary.completed_tasks << "/" << result.summary.total_tasks << "\n";
        std::cout << "Makespan: " << result.summary.makespan << "\n";
        std::cout << "Throughput: " << result.summary.throughput << "\n";
        std::cout << "Average completion time: " << result.summary.average_completion_time << "\n";
        std::cout << "Average wait time: " << result.summary.average_wait_time << "\n";
        std::cout << "Scheduler latency (ns): " << result.summary.scheduler_latency_ns << "\n";

        if (!summary_out.empty()) {
            scheduler::write_summary_csv(summary_out, result.summary, strategy, simulation_config);
        }
        if (!trace_out.empty()) {
            scheduler::write_trace_csv(trace_out, result.traces);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
