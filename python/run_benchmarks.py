import argparse
import csv
import itertools
import random
import subprocess
from pathlib import Path


def write_scenario(path: Path, tasks):
    with path.open("w", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(["id", "arrival_time", "total_runtime", "priority", "dependencies"])
        for task in tasks:
            writer.writerow(task)


def generate_tasks(task_count: int, arrival_window: int, dependency_span: int):
    rng = random.Random(7)
    tasks = []
    for index in range(task_count):
        deps = []
        if index > 0 and rng.random() < 0.35:
            deps.append(f"task_{max(0, index - rng.randint(1, dependency_span))}")
        tasks.append(
            [
                f"task_{index}",
                rng.randint(0, arrival_window),
                rng.randint(1, 15),
                rng.randint(1, 10),
                ";".join(deps),
            ]
        )
    return tasks


def run_binary(binary: Path, scenario: Path, strategy: str, workers: int, summary_path: Path):
    command = [
        str(binary),
        "--scenario",
        str(scenario),
        "--strategy",
        strategy,
        "--workers",
        str(workers),
        "--quantum",
        "4",
        "--contention",
        "0.18",
        "--summary-out",
        str(summary_path),
    ]
    subprocess.run(command, check=True)


def main():
    parser = argparse.ArgumentParser(description="Run scheduler benchmarks and collect CSV summaries.")
    parser.add_argument("--binary", required=True, help="Path to scheduler_sim executable")
    parser.add_argument("--output-dir", default="benchmarks/generated", help="Directory for generated scenarios and results")
    args = parser.parse_args()

    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)
    binary = Path(args.binary)

    strategies = ["priority", "sjf", "rr"]
    worker_counts = [2, 4, 8]
    loads = [50, 200, 1000]

    aggregate_rows = []
    for load, workers, strategy in itertools.product(loads, worker_counts, strategies):
        scenario_path = output_dir / f"scenario_{load}.csv"
        if not scenario_path.exists():
            write_scenario(scenario_path, generate_tasks(load, arrival_window=max(10, load // 5), dependency_span=10))

        summary_path = output_dir / f"summary_{strategy}_{workers}_{load}.csv"
        run_binary(binary, scenario_path, strategy, workers, summary_path)

        with summary_path.open() as handle:
            reader = csv.DictReader(handle)
            aggregate_rows.extend(reader)

    aggregate_path = output_dir / "benchmark_results.csv"
    if aggregate_rows:
        with aggregate_path.open("w", newline="") as handle:
            writer = csv.DictWriter(handle, fieldnames=list(aggregate_rows[0].keys()))
            writer.writeheader()
            writer.writerows(aggregate_rows)

    print(f"Wrote aggregate benchmark data to {aggregate_path}")


if __name__ == "__main__":
    main()
