"""Plot schema-2 GPU intervals and report coverage without double-counting AS details."""
import argparse
import csv
import glob
import math
import re
import statistics
from pathlib import Path


LABELS = {
    "skinning": "Skinning", "as_update": "AS update", "prepass": "Geometry prepass",
    "reflection_trace": "Reflection trace", "reflection_temporal": "Reflection temporal",
    "reflection_filter": "Reflection spatial", "ssao": "SSAO", "blur": "AO blur",
    "resolve": "AO resolve", "temporal": "AO temporal / copy",
    "hiz": "Hi-Z", "culling": "Culling / inspector", "shadow": "Shadow map", "main": "Main pass",
}


def merge_intervals(intervals):
    merged = []
    for start, end in sorted(intervals):
        if merged and start <= merged[-1][1]:
            merged[-1] = (merged[-1][0], max(end, merged[-1][1]))
        else:
            merged.append((start, end))
    return merged


def account_frame(row, regions):
    total = row["total_ms"]
    intervals = []
    for region in regions:
        start, end = row[f"{region}_start_ms"], row[f"{region}_end_ms"]
        active = row[f"{region}_active"]
        if active not in (0, 1) or start < -1e-6 or end < start or end > total + 1e-6:
            raise ValueError(f"Invalid interval for {region} in frame {row['frame']}")
        if active:
            intervals.append((max(0, start), min(total, end)))
    merged = merge_intervals(intervals)
    covered = sum(end - start for start, end in merged)
    phase_sum = sum(end - start for start, end in intervals)
    gaps = []
    cursor = 0
    for start, end in merged:
        if start > cursor:
            gaps.append((cursor, start))
        cursor = end
    if cursor < total:
        gaps.append((cursor, total))
    return {
        "total_ms": total, "phase_sum_ms": phase_sum, "covered_ms": covered,
        "uncovered_ms": max(0, total - covered), "overlap_ms": max(0, phase_sum - covered),
        "residual_ms": total - phase_sum,
    }, gaps


def read_capture(path):
    with path.open(encoding="utf-8-sig") as source:
        metadata = source.readline()
        reader = csv.DictReader(source)
        columns = reader.fieldnames or []
        regions = [name.removesuffix("_start_ms") for name in columns if name.endswith("_start_ms")]
        expected = re.search(r" measured=(\d+)", metadata)
        if not regions or "timingSchema=2" not in metadata:
            raise ValueError(f"Schema-2 interval capture required: {path}")
        required = ["frame", "total_ms"] + [f"{name}_{suffix}" for name in regions
                                                 for suffix in ("start_ms", "end_ms", "active")]
        if any(name not in columns for name in required):
            raise ValueError(f"Missing interval columns: {path}")
        rows = [{name: float(value) for name, value in row.items()} for row in reader]
    if not expected or len(rows) != int(expected[1]) or len(rows) < 2:
        raise ValueError(f"Incomplete capture: {path}")
    for index, row in enumerate(rows):
        if row["frame"] != index or any(not math.isfinite(value) or value < 0 for value in row.values()):
            raise ValueError(f"Invalid frame or timestamp: {path}, frame {index}")
        account_frame(row, regions)
    return metadata.strip(), regions, rows


def describe(values):
    ordered = sorted(values)
    return statistics.mean(values), statistics.median(values), ordered[math.ceil(.95 * len(ordered)) - 1]


def create_plot(captures, regions, output, all_rows):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.ticker import MaxNLocator

    means = {}
    deviations = {}
    active_regions = [name for name in regions if any(row[f"{name}_active"] for row in all_rows)]
    for region in active_regions:
        runs = [statistics.mean(row[f"{region}_end_ms"] - row[f"{region}_start_ms"]
                                if row[f"{region}_active"] else 0 for row in rows)
                for _, _, rows in captures]
        means[region] = statistics.mean(row[f"{region}_end_ms"] - row[f"{region}_start_ms"]
                                        if row[f"{region}_active"] else 0 for row in all_rows)
        deviations[region] = statistics.stdev(runs) if len(runs) > 1 else 0
    median_total = statistics.median(row["total_ms"] for row in all_rows)
    representative = min(all_rows, key=lambda row: abs(row["total_ms"] - median_total))
    accounts = [account_frame(row, regions)[0] for row in all_rows]
    average = {key: statistics.mean(row[key] for row in accounts) for key in accounts[0]}
    fig, (bars, timeline) = plt.subplots(1, 2, figsize=(14, 7), gridspec_kw={"width_ratios": [1, 1.15]})
    colors = {name: plt.get_cmap("tab20")(index % 20) for index, name in enumerate(regions)}
    ranked = sorted(active_regions, key=lambda name: means[name], reverse=True)
    bars.barh(range(len(ranked)), [means[name] for name in ranked],
              xerr=[deviations[name] for name in ranked], color=[colors[name] for name in ranked], capsize=3)
    bars.set_yticks(range(len(ranked)), [LABELS.get(name, name) for name in ranked])
    bars.invert_yaxis()
    for index, name in enumerate(ranked):
        bars.text(means[name] + deviations[name] + .008, index, f"{means[name]:.4f}", va="center", fontsize=9)
    bars.set_xlim(0, max(means.values(), default=0) * 1.28 + .05)
    bars.set_xlabel("GPU interval duration (ms)")
    bars.set_title("Mean phase intervals\nError bars show SD of run means", fontsize=11)
    bars.grid(axis="x", alpha=.2)
    shown = [name for name in regions if representative[f"{name}_active"]]
    for index, name in enumerate(shown):
        start, end = representative[f"{name}_start_ms"], representative[f"{name}_end_ms"]
        timeline.barh(index, end - start, left=start, color=colors[name], height=.7)
    _, gaps = account_frame(representative, regions)
    for start, end in gaps:
        timeline.axvspan(start, end, color="grey", alpha=.2)
    timeline.set_yticks(range(len(shown)), [LABELS.get(name, name) for name in shown])
    timeline.invert_yaxis()
    timeline.set_xlim(0, max(.001, representative["total_ms"]) * 1.02)
    timeline.set_xlabel("Time from frame-start timestamp (ms)")
    timeline.set_title(f"Frame nearest the median total ({representative['total_ms']:.4f} ms)\nGrey bands show uncovered intervals", fontsize=11)
    timeline.grid(axis="x", alpha=.2)
    for axis in (bars, timeline):
        axis.xaxis.set_major_locator(MaxNLocator(6))
        axis.spines[["top", "right"]].set_visible(False)
    fig.suptitle(f"Measured GPU frame profile | runs {len(captures)} | frames {len(all_rows)}", fontsize=15)
    metadata = captures[0][1]
    device = re.search(r"device=(.*?) driverRaw=", metadata)
    dimensions = re.search(r"width=(\d+) height=(\d+)", metadata)
    if device and dimensions:
        fig.text(.5, .925, f"{device[1]} | {dimensions[1]} x {dimensions[2]}", ha="center", fontsize=10)
    detail = " | ".join(f"{name} {statistics.mean(row[field] for row in all_rows):.4f}"
                         for name, field in [("gather", "gather_ms"), ("BLAS", "blas_update_ms"), ("TLAS", "tlas_update_ms")])
    fig.text(.04, .075, f"Mean total {average['total_ms']:.4f} ms | uncovered {average['uncovered_ms']:.4f} ms | interval overlap {average['overlap_ms']:.4f} ms", fontsize=10)
    fig.text(.04, .045, f"AS detail, nested within AS update (ms) | {detail}", fontsize=9)
    fig.text(.04, .018, "Phase intervals include waits and can overlap. AO temporal brackets compute/history work or an off-path copy. CPU/present time is outside this interval.", fontsize=8)
    fig.tight_layout(rect=(0, .11, 1, .91))
    fig.savefig(str(output) + ".png", dpi=180)
    fig.savefig(str(output) + ".svg", metadata={"Date": None})
    svg = Path(str(output) + ".svg")
    svg.write_text("\n".join(line.rstrip() for line in svg.read_text(encoding="utf-8").splitlines()) + "\n",
                   encoding="utf-8")
    plt.close(fig)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", help="CSV paths or wildcard patterns")
    parser.add_argument("--output-prefix", required=True, type=Path)
    args = parser.parse_args()
    paths = sorted({Path(path) for pattern in args.files for path in glob.glob(pattern)})
    if not paths:
        parser.error("No capture files matched")
    captures = []
    regions = None
    configuration = None
    for path in paths:
        metadata, names, rows = read_capture(path)
        if regions is not None and names != regions:
            raise ValueError("Capture interval schemas differ")
        current_configuration = re.sub(r" warmup=\d+ measured=\d+", "", metadata)
        if configuration is not None and current_configuration != configuration:
            raise ValueError("Capture configurations differ; plot each configuration separately")
        configuration = current_configuration
        regions = names
        captures.append((path.as_posix(), metadata, rows))
    all_rows = [row for _, _, rows in captures for row in rows]
    args.output_prefix.parent.mkdir(parents=True, exist_ok=True)
    groups = captures + [("ALL", "", all_rows)]
    with Path(str(args.output_prefix) + "-stages.csv").open("w", encoding="utf-8", newline="") as output:
        writer = csv.writer(output, lineterminator="\n")
        writer.writerow(["file", "samples", "region", "active_frames", "mean_ms", "median_ms", "p95_ms"])
        for filename, _, rows in groups:
            for region in regions:
                durations = [row[f"{region}_end_ms"] - row[f"{region}_start_ms"]
                             if row[f"{region}_active"] else 0 for row in rows]
                writer.writerow([filename, len(rows), region, sum(row[f"{region}_active"] for row in rows)]
                                + [f"{value:.9f}" for value in describe(durations)])
    with Path(str(args.output_prefix) + "-accounting.csv").open("w", encoding="utf-8", newline="") as output:
        writer = csv.writer(output, lineterminator="\n")
        writer.writerow(["file", "samples", "quantity", "mean_ms", "median_ms", "p95_ms"])
        for filename, _, rows in groups:
            accounts = [account_frame(row, regions)[0] for row in rows]
            for key in accounts[0]:
                writer.writerow([filename, len(rows), key] + [f"{value:.9f}" for value in describe([row[key] for row in accounts])])
    create_plot(captures, regions, args.output_prefix, all_rows)
    print(f"Validated {len(captures)} runs and {len(all_rows)} frames; wrote {args.output_prefix} outputs")


if __name__ == "__main__":
    main()
