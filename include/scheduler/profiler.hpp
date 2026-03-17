#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace scheduler {

class Profiler {
public:
    void increment(const std::string& counter, std::uint64_t amount = 1) {
        counters_[counter] += amount;
    }

    void add_timing_ns(const std::string& name, std::uint64_t duration_ns) {
        timings_ns_[name] += duration_ns;
    }

    std::uint64_t counter(const std::string& name) const;
    std::uint64_t timing_ns(const std::string& name) const;
    const std::unordered_map<std::string, std::uint64_t>& counters() const { return counters_; }
    const std::unordered_map<std::string, std::uint64_t>& timings() const { return timings_ns_; }

private:
    std::unordered_map<std::string, std::uint64_t> counters_;
    std::unordered_map<std::string, std::uint64_t> timings_ns_;
};

class ScopedTimer {
public:
    ScopedTimer(Profiler& profiler, std::string metric_name);
    ~ScopedTimer();

private:
    Profiler& profiler_;
    std::string metric_name_;
    std::chrono::steady_clock::time_point start_;
};

}  // namespace scheduler
