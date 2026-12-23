"""Sends the phrases through the chat of the real viewer and scores what it did.

python -I tools/assistant_eval/run_viewer.py --viewer build/release/src/rtx-viewer.exe --set test
See README.md in this folder.
"""

import argparse
import json
import os
import pathlib
import re
import statistics
import subprocess
import sys
import tempfile
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import scene_sim  # noqa: E402

CUBE = HERE.parents[1] / "tests" / "data" / "cube.obj"
PER_VIEWER = 25  # phrases: an environment variable cannot be longer than 32767 characters


def script_of(cases, data):
    commands = []
    for case in cases:
        start = data["scenes"][case["scene"]]
        commands += [*start, case["text"], "/list"]
        # Every mesh that can be there now. Deleting a missing one is a harmless error.
        ends = [start, *([*start, *a] for a in case.get("accept", []) if a != "none")]
        meshes = {mesh: None for end in ends for mesh in scene_sim.build(data["models"], end).meshes}
        commands += [f'/delete mesh "{mesh}"' for mesh in meshes]
    return commands


def answers_of(log):
    """[(message, answer)] in the order of the messages; answers can have several lines."""
    messages, answers, target, seconds = [], [], None, []
    for line in log.splitlines():
        if "chat < " in line:
            messages.append(line.split("chat < ", 1)[1])
            target = None
        elif "chat > " in line:
            answers.append([line.split("chat > ", 1)[1]])
            target = answers[-1]
        elif found := re.search(r"Language model: ([\d.]+) s", line):
            seconds.append(float(found[1]))
            target = None
        elif re.match(r"\[(info |warn |error|fatal)\] ", line):
            target = None
        elif target is not None:
            target.append(line)
    return messages, answers, seconds


def video_memory(viewer_pid, stop, peak):
    """Dedicated video memory of the viewer's llama-server in MB; Windows only."""
    script = (f"$p=(Get-CimInstance Win32_Process -Filter \"ParentProcessId={viewer_pid} and "
              "Name='llama-server.exe'\").ProcessId; if($p){((Get-Counter "
              "\"\\GPU Process Memory(pid_$($p)_*)\\Dedicated Usage\" -EA SilentlyContinue).CounterSamples"
              "|measure CookedValue -Sum).Sum/1MB}")
    while not stop.wait(2):
        out = subprocess.run(["powershell", "-NoProfile", "-Command", script], capture_output=True, text=True)
        if value := out.stdout.strip().replace(",", "."):
            peak.append(float(value))


def run_viewer(args, commands, folder):
    env = dict(os.environ, RTX_VIEWER_COMMANDS=";".join(commands), RTX_VIEWER_ASSETS=str(folder),
               RTX_VIEWER_DUMP_FRAME=str(folder / "end.ppm"), RTX_VIEWER_EXIT_AFTER_DUMP="1")
    if args.model:
        env["RTX_VIEWER_LLM_MODEL"] = args.model
    if args.device:
        env["RTX_VIEWER_LLM_DEVICE"] = args.device
    log = folder / "viewer.log"
    with open(log, "wb") as out:
        viewer = subprocess.Popen([str(pathlib.Path(args.viewer).resolve())], env=env, stdout=out, stderr=out)
        stop, peak = threading.Event(), []
        watch = threading.Thread(target=video_memory, args=(viewer.pid, stop, peak))
        if sys.platform == "win32":
            watch.start()
        try:
            viewer.wait(timeout=args.timeout)
        finally:
            if viewer.poll() is None:
                viewer.kill()
            stop.set()
    return log.read_text(encoding="utf-8", errors="replace"), max(peak, default=0.0)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--viewer", required=True)
    p.add_argument("--set", default="test", help="dev, test or holdout; several with a comma")
    p.add_argument("--model", help="RTX_VIEWER_LLM_MODEL")
    p.add_argument("--device", help="RTX_VIEWER_LLM_DEVICE")
    p.add_argument("--timeout", type=int, default=300, help="seconds for each viewer")
    p.add_argument("--out", help="write the results as JSON")
    args = p.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    data = json.loads((HERE / "phrases.json").read_text(encoding="utf-8"))
    cases = [case for name in args.set.split(",") for case in data[name]]

    rows, memory, started = [], 0.0, time.perf_counter()
    with tempfile.TemporaryDirectory() as temporary:
        folder = pathlib.Path(temporary)
        for model in data["models"]:
            (folder / f"{model}.obj").write_bytes(CUBE.read_bytes())
        for first in range(0, len(cases), PER_VIEWER):
            part = cases[first:first + PER_VIEWER]
            commands = script_of(part, data)
            log, peak = run_viewer(args, commands, folder)
            memory = max(memory, peak)
            messages, answers, seconds = answers_of(log)
            if messages != commands or len(answers) != len(commands) or len(seconds) != len(part):
                sys.exit(f"{len(messages)} messages, {len(answers)} answers, {len(seconds)} sentences for "
                         f"{len(commands)} messages\n{log[-3000:]}")
            for case in part:
                at = commands.index(case["text"])
                answer, listed = answers[at], "\n".join(answers[at + 1])
                shown = [line.removeprefix("[error] ") for line in answer]
                shown = [line for line in shown if line.startswith("/")]
                scene = scene_sim.build(data["models"], data["scenes"][case["scene"]])
                try:
                    scene.run_group(shown)
                except scene_sim.CommandError:
                    pass
                # The commands in the chat must describe what is really in the scene.
                if missing := [name for name in scene.instances() if name not in listed]:
                    print(f"{case['id']}: the scene has no {missing}:\n{listed}")
                verdict = scene_sim.judge(case, data["scenes"][case["scene"]], data["models"], scene)
                rows.append({"id": case["id"], "verdict": verdict, "seconds": seconds.pop(0),
                             "commands": shown, "answer": answer})
                if verdict != "ok":
                    print(f"{verdict:12} {case['id']} {case['text']} -> {shown or answer}")
    count = {v: sum(r["verdict"] == v for r in rows)
             for v in ("ok", "refused", "wrong", "wrong_delete", "wrong_query")}
    summary = {"set": args.set, "model": args.model, "phrases": len(rows), **count,
               "median_seconds": statistics.median(r["seconds"] for r in rows),
               "longest_seconds": max(r["seconds"] for r in rows), "video_memory_mb": round(memory),
               "all_seconds": round(time.perf_counter() - started)}
    print(json.dumps(summary))
    if args.out:
        pathlib.Path(args.out).write_text(json.dumps({**summary, "rows": rows}, ensure_ascii=False, indent=1) + "\n",
                                          encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
