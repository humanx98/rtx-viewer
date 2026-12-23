"""Runs the phrases through one model in llama-server and scores the resulting scenes.

python -I tools/assistant_eval/evaluate.py --server <llama-server> --model <file.gguf> --device Vulkan1
See README.md in this folder.
"""

import argparse
import json
import pathlib
import platform
import re
import secrets
import socket
import statistics
import subprocess
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import scene_sim  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
PROMPT = (ROOT / "prompts" / "simple_mode.txt").read_text(encoding="utf-8")
SCHEMA = json.loads((ROOT / "prompts" / "simple_mode_schema.json").read_text(encoding="utf-8"))


def tools_of(schema):
    # Every operation is described in one line of the instructions: "- move {instance, x, y, z}: ...".
    about = dict(re.findall(r"^- (\w+) \{.*?\}: (.*)$", PROMPT, re.MULTILINE))
    tools = []
    for op in schema["properties"]["operations"]["items"]["anyOf"]:
        properties = {k: v for k, v in op["properties"].items() if k != "op"}
        tools.append({"type": "function", "function": {
            "name": op["properties"]["op"]["const"], "description": about[op["properties"]["op"]["const"]],
            "parameters": {"type": "object", "properties": properties, "required": list(properties)}}})
    return tools


def user_text(scene, message):
    lines = ["Models: " + ", ".join(scene.models)]
    if scene.meshes:
        lines.append("Scene:")
        lines += [f"- mesh {quoted(mesh)}: {', '.join(map(quoted, instances)) or 'no instances'}"
                  for mesh, instances in scene.meshes.items()]
        hidden = [name for name, placement in scene.instances().items() if placement["hidden"]]
        lines += ["Hidden: " + ", ".join(map(quoted, hidden))] if hidden else []
    else:
        lines.append("Scene: empty")
    return "\n".join([*lines, "Message: " + message])


def quoted(name):
    return f'"{name}"' if " " in name or not name else name


DELETE = ("идал", "рибер", "рибра", "ітр", "итер", "абер", "абра", "чист", "чищ", "орожн", "геть", "нищ", "икин",
          "кинь", "елете", "elet", "emov", "clear", "lear", "empty", "mpty")
EVERYTHING = ("все", "Все", "всі", "Всі", "усе", "Усе", "усі", "Усі", "всю", "сцен", "Сцен", "чист", "орожн", "scene",
              "all", "very", "everything")


def can_mean_clear(message):
    """canMeanClear() of the viewer."""
    text = message.replace(" ", "")
    return any(w in text for w in DELETE) and any(w in text for w in EVERYTHING)


class Translator:
    """Operations of the model to text commands, with the rules of the viewer (data-model.md)."""

    PLACE = {"move": "/move", "set_position": "/position", "rotate": "/rotate", "set_rotation": "/rotation",
             "scale_by": "/resize", "set_scale": "/scale"}

    def __init__(self, scene):
        self.scene = scene
        self.newest = None
        self.added = {}  # mesh -> its instance that this answer added last

    @staticmethod
    def new_name(op):
        """The name for something added; "new" is the word for the newest instance and the name of
        the model is a repetition, not a name."""
        name = (op.get("name") or "").strip()
        return "" if name.lower() in ("new", op["model"].lower()) else name

    def instance(self, name):
        if name.lower() == "new" and self.newest:
            return self.newest
        for mesh, instances in self.scene.meshes.items():
            if mesh.lower() == name.lower() and mesh in self.added:
                return self.added[mesh]
            if mesh.lower() == name.lower() and len(instances) == 1:
                return next(iter(instances))
        return name

    def command(self, op):
        kind = op["op"]
        if kind in self.PLACE:
            return f"{self.PLACE[kind]} {quoted(self.instance(op['instance']))} {op['x']} {op['y']} {op['z']}"
        if kind == "add":
            loaded = any(m.lower() == op["model"].lower() for m in self.scene.meshes)
            name = f" {quoted(self.new_name(op))}" if self.new_name(op) else ""
            return f"/add {'instance' if loaded else 'mesh'} {quoted(op['model'])}{name}"
        if kind == "delete_instance":
            return f"/delete instance {quoted(self.instance(op['instance']))}"
        if kind == "delete_mesh":
            return f"/delete mesh {quoted(op['mesh'])}"
        if kind == "rename":
            target = self.newest if op["object"].lower() == "new" and self.newest else op["object"]
            return f"/rename {quoted(target)} {quoted(op['name'])}"
        if kind == "set_matrix":
            return f"/matrix {quoted(self.instance(op['instance']))} {' '.join(map(str, op['rows']))}"
        if kind in ("hide", "show"):
            return f"/{kind} {quoted(self.instance(op['instance']))}"
        if kind == "save_snapshot":
            return f"/snapshot {quoted(op['name'])}" if op["name"] else "/snapshot"
        if kind == "set":
            return f"/set {op['setting']} {op['value']}"
        if kind == "camera_view":
            return f"/camera {op['side']}"
        if kind == "camera_frame":
            newest = self.added.get(next((m for m in self.added if m.lower() == op["object"].lower()), None))
            return f"/camera frame {quoted(newest or op['object'])}"
        if kind in ("camera_closer", "camera_farther"):
            return f"/camera {kind.removeprefix('camera_')} {op['factor']}"
        if kind == "camera_orbit":
            return f"/camera orbit {op['right']} {op['up']}"
        if kind in ("camera_position", "camera_look_at"):
            return f"/camera {'position' if kind == 'camera_position' else 'look'} {op['x']} {op['y']} {op['z']}"
        if kind == "describe":
            return f"/info {quoted(op['object'])}"
        return {"delete_everything": "/clear", "camera_reset": "/camera reset", "show_camera": "/camera",
                "show_settings": "/settings", "pause": "/pause", "resume": "/resume", "undo": "/undo", "list_scene": "/list", "list_models": "/models"}[kind]

    def run(self, operations, message):
        """Returns the commands and the error that stopped them."""
        commands = []
        if any(o.get("op") == "delete_everything" for o in operations or []) and not can_mean_clear(message):
            return commands, "clear without words for it"
        if not operations or any(o.get("op") == "cannot" for o in operations):
            return commands, "cannot"
        before, steps = self.scene.state(), len(self.scene.history)
        error = None
        for op in operations:
            known = set(self.scene.instances())
            try:
                command = self.command(op)
                commands.append(command)
                self.scene.run(command)
            except (scene_sim.CommandError, KeyError, ValueError, TypeError, IndexError, AttributeError) as e:
                error = f"{type(e).__name__}: {e}"
                break
            added = set(self.scene.instances()) - known
            if op["op"] == "add" and added:
                self.newest = added.pop()
                self.added[self.scene._instance(self.newest)[0]] = self.newest
        if len(self.scene.history) > steps:  # one sentence is one step of undo
            del self.scene.history[steps:]
            self.scene.history.append(before)
        return commands, error


class Server:
    def __init__(self, args):
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        self.key = secrets.token_hex(16)
        self.body = json.loads(args.body)
        command = [str(pathlib.Path(args.server).resolve()), "-m", args.model, "-c", str(args.context), "-np", "1", "--host", "127.0.0.1",
                   "--port", str(self.port), "--api-key", self.key, "--no-ui", "--offline", "--no-mmproj",
                   "--reasoning", "off", "--reasoning-budget", "0", "--fit", "off", "--cache-ram", "0", *args.extra.split()]
        command += ["-dev", "none", "-ngl", "0"] if args.device == "cpu" else ["-dev", args.device, "-ngl", "all"]
        self.log = open(args.log, "wb")
        start = time.perf_counter()
        self.process = subprocess.Popen(command, stdout=self.log, stderr=self.log)
        while True:
            if self.process.poll() is not None:
                raise SystemExit(f"llama-server ended with {self.process.returncode}, see {args.log}")
            try:
                with urllib.request.urlopen(f"http://127.0.0.1:{self.port}/health", timeout=2) as r:
                    if r.status == 200:
                        break
            except (urllib.error.URLError, OSError):
                pass
            time.sleep(0.05)
        self.load_seconds = time.perf_counter() - start

    def chat(self, messages, mode):
        body = {"messages": messages, "temperature": 0, "max_tokens": 700, "cache_prompt": True, **self.body}
        if mode == "schema":
            body["response_format"] = {"type": "json_schema", "json_schema": {"name": "answer", "schema": SCHEMA}}
        else:
            body.update(tools=tools_of(SCHEMA), tool_choice="required", parallel_tool_calls=True)
        request = urllib.request.Request(
            f"http://127.0.0.1:{self.port}/v1/chat/completions", json.dumps(body).encode(),
            {"Content-Type": "application/json", "Authorization": f"Bearer {self.key}"})
        start = time.perf_counter()
        try:
            with urllib.request.urlopen(request, timeout=300) as r:
                reply = json.load(r)
        except urllib.error.HTTPError as e:
            return None, time.perf_counter() - start, {"error": e.read().decode(errors="replace")[:500]}
        return reply["choices"][0]["message"], time.perf_counter() - start, reply.get("timings", {})

    def memory(self):
        """(video memory, shared GPU memory, private RAM) of the server in MB; Windows only."""
        if platform.system() != "Windows":
            return None
        pid = self.process.pid
        script = (f"$c=(Get-Counter '\\GPU Process Memory(pid_{pid}_*)\\Dedicated Usage',"
                  f"'\\GPU Process Memory(pid_{pid}_*)\\Shared Usage' -EA SilentlyContinue).CounterSamples;"
                  "$d=($c|?{$_.Path -like '*dedicated*'}|measure CookedValue -Sum).Sum;"
                  "$s=($c|?{$_.Path -like '*shared*'}|measure CookedValue -Sum).Sum;"
                  f"$p=Get-Process -Id {pid}; '{{0:F0}} {{1:F0}} {{2:F0}} {{3:F0}}' -f "
                  "($d/1MB),($s/1MB),($p.PrivateMemorySize64/1MB),($p.WorkingSet64/1MB)")
        out = subprocess.run(["powershell", "-NoProfile", "-Command", script], capture_output=True, text=True)
        try:
            values = [float(v.replace(",", ".")) for v in out.stdout.split()]
            return dict(zip(("gpu_dedicated", "gpu_shared", "private", "working_set"), values))
        except ValueError:
            return None

    def stop(self):
        self.process.kill()
        self.process.wait()
        self.log.close()


def operations_of(message, mode):
    if message is None:
        return None
    try:
        if mode == "schema":
            return json.loads(message["content"])["operations"]
        return [{"op": c["function"]["name"], **json.loads(c["function"]["arguments"])}
                for c in message.get("tool_calls") or []]
    except (json.JSONDecodeError, KeyError, TypeError):
        return None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--server", required=True)
    p.add_argument("--model", required=True)
    p.add_argument("--device", default="Vulkan0", help="name from llama-server --list-devices, or cpu")
    p.add_argument("--modes", default="schema,tools")
    p.add_argument("--set", default="test", help="dev, test or conversations; several with a comma")
    p.add_argument("--limit", type=int, default=0, help="only every n-th phrase so that about this many run")
    p.add_argument("--context", type=int, default=4096)
    p.add_argument("--extra", default="", help="more arguments for llama-server")
    p.add_argument("--body", default="{}", help="more fields of every request, as JSON")
    p.add_argument("--prompt", help="other instructions than prompts/simple_mode.txt")
    p.add_argument("--schema", help="another schema than prompts/simple_mode_schema.json")
    p.add_argument("--log", default="llama-server.log")
    p.add_argument("--out", help="write the results as JSON")
    p.add_argument("--verbose", action="store_true")
    args = p.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    if args.prompt:
        global PROMPT
        PROMPT = pathlib.Path(args.prompt).read_text(encoding="utf-8")
    if args.schema:
        global SCHEMA
        SCHEMA = json.loads(pathlib.Path(args.schema).read_text(encoding="utf-8"))
    data = json.loads((pathlib.Path(__file__).parent / "phrases.json").read_text(encoding="utf-8"))
    models = data["models"]
    server = Server(args)
    results = {"model": pathlib.Path(args.model).name, "device": args.device, "context": args.context,
               "load_seconds": round(server.load_seconds, 2), "runs": []}
    try:
        for mode in args.modes.split(","):
            # The first request reads the instructions; later ones find them in the cache.
            warm = [{"role": "system", "content": PROMPT},
                    {"role": "user", "content": user_text(scene_sim.build(models, []), "Привіт")}]
            _, first_seconds, first_timing = server.chat(warm, mode)
            for name in args.set.split(","):
                cases = data[name]
                if args.limit and len(cases) > args.limit:
                    cases = cases[::len(cases) // args.limit][:args.limit]
                rows = []
                for case in cases:
                    commands = data["scenes"][case["scene"]]
                    scene = scene_sim.build(models, commands)
                    history, seconds, ran, raw = [], [], [], []
                    for text in case.get("turns", [case.get("text")]):
                        user = {"role": "user", "content": user_text(scene, text)}
                        message, used, timing = server.chat(
                            [{"role": "system", "content": PROMPT}, *history, user], mode)
                        operations = operations_of(message, mode)
                        done, error = Translator(scene).run(operations, text)
                        seconds.append(used)
                        ran += done
                        raw.append(operations if operations is not None else (message or timing))
                        history += [user, {"role": "assistant",
                                           "content": json.dumps({"operations": operations}, ensure_ascii=False)}]
                    verdict = scene_sim.judge(case, commands, models, scene)
                    rows.append({"id": case["id"], "verdict": verdict, "seconds": round(max(seconds), 3),
                                 "commands": ran, "stopped_by": error, "answer": raw})
                    if args.verbose:
                        print(f"{verdict:13}{max(seconds):6.2f}s {case['id']} "
                              f"{case.get('text') or case['turns']} -> {ran} {error or ''}")
                count = {v: sum(r["verdict"] == v for r in rows)
                         for v in ("ok", "refused", "wrong", "wrong_delete", "wrong_query")}
                times = sorted(r["seconds"] for r in rows)
                run = {"mode": mode, "set": name, "phrases": len(rows), **count,
                       "first_request_seconds": round(first_seconds, 2),
                       "prompt_tokens": first_timing.get("prompt_n"),
                       "median_seconds": round(statistics.median(times), 2), "longest_seconds": times[-1],
                       "memory_mb": server.memory(), "rows": rows}
                results["runs"].append(run)
                print(results["model"], args.device, f"load {results['load_seconds']} s",
                      json.dumps({k: v for k, v in run.items() if k != "rows"}))
    finally:
        server.stop()
    if args.out:
        pathlib.Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        pathlib.Path(args.out).write_text(json.dumps(results, ensure_ascii=False, indent=1) + "\n",
                                          encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
