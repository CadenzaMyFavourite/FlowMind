import argparse
from pathlib import Path

import matplotlib.pyplot as plt
import pandas as pd


def plot_metric(data: pd.DataFrame, metric: str, output_dir: Path):
    fig, ax = plt.subplots(figsize=(10, 6))
    for strategy, group in data.groupby("strategy"):
        ordered = group.sort_values(["workers", "total_tasks"])
        ax.plot(ordered["total_tasks"], ordered[metric], marker="o", label=strategy)

    ax.set_title(f"{metric.replace('_', ' ').title()} by Load")
    ax.set_xlabel("Tasks")
    ax.set_ylabel(metric.replace("_", " ").title())
    ax.legend()
    ax.grid(True, alpha=0.3)
    fig.tight_layout()
    fig.savefig(output_dir / f"{metric}.png", dpi=160)


def main():
    parser = argparse.ArgumentParser(description="Visualize scheduler benchmark CSV output.")
    parser.add_argument("--input", required=True, help="benchmark_results.csv path")
    parser.add_argument("--output-dir", default="benchmarks/plots", help="Directory for charts")
    args = parser.parse_args()

    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    data = pd.read_csv(args.input)
    for column in [
        "throughput",
        "makespan",
        "average_completion_time",
        "average_wait_time",
        "scheduler_latency_ns",
    ]:
        plot_metric(data, column, output_dir)

    print(f"Wrote plots to {output_dir}")


if __name__ == "__main__":
    main()
