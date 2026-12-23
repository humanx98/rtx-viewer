"""A small model of the viewer's scene: runs the text commands of the chat and compares the results.

It knows only what the comparison needs. Placements are relative to the size after loading, as the
viewer shows them, so no mesh is read.
"""

import copy
import math
import re


class CommandError(Exception):
    pass


def split(command):
    return [quoted or word for quoted, word in re.findall(r'"([^"]*)"|(\S+)', command)]


def _matmul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]


def _rotation(degrees):
    (sx, cx), (sy, cy), (sz, cz) = ((math.sin(math.radians(d)), math.cos(math.radians(d))) for d in degrees)
    x = [[1, 0, 0], [0, cx, -sx], [0, sx, cx]]
    y = [[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]]
    z = [[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]]
    return _matmul(z, _matmul(y, x))


class Scene:
    def __init__(self, models):
        self.models = models
        self.meshes = {}  # name -> {instance name -> placement}
        self.history = []
        self.queries = []

    # --- names ---
    def _mesh(self, name):
        for known in self.meshes:
            if known.lower() == name.lower():
                return known
        raise CommandError(f"no mesh {name}")

    def _instance(self, name):
        for mesh, instances in self.meshes.items():
            for known in instances:
                if known.lower() == name.lower():
                    return mesh, known
        raise CommandError(f"no instance {name}")

    def _taken(self, name):
        names = [*self.meshes, *(i for m in self.meshes.values() for i in m)]
        return any(n.lower() == name.lower() for n in names)

    def _free(self, name):
        if self._taken(name):
            raise CommandError(f"the name {name} is taken")
        return name

    def _add_instance(self, mesh, name=None):
        number = 1
        while name is None:
            if not self._taken(f"{mesh}_{number}"):
                name = f"{mesh}_{number}"
            number += 1
        self.meshes[mesh][self._free(name)] = {
            "position": [0.0] * 3, "rotation": _rotation([0, 0, 0]), "scale": [1.0] * 3, "matrix": None}

    # --- commands ---
    def run(self, command, record=True):
        before = copy.deepcopy(self.meshes)
        words = split(command)
        changed = self._apply(words[0], words[1:])
        if changed and record:
            self.history.append(before)

    def run_group(self, commands):
        """The commands of one sentence are one step for undo. Stops at the first error."""
        before = copy.deepcopy(self.meshes)
        steps = len(self.history)
        try:
            for command in commands:
                self.run(command)
        finally:
            if len(self.history) > steps:
                del self.history[steps:]
                self.history.append(before)

    def _apply(self, name, args):
        if name in ("/list", "/models", "/info", "/bounds"):
            if args:
                try:
                    self._mesh(args[0])
                except CommandError:
                    self._instance(args[0])
            self.queries.append(" ".join([name.replace("/bounds", "/info"), *args]).lower())
            return False
        if name == "/undo":
            if not self.history:
                raise CommandError("nothing to undo")
            self.meshes = self.history.pop()
            return False
        if name == "/add" and args[0] == "mesh":
            model = next((m for m in self.models if m.lower() == args[1].lower()), None)
            if model is None:
                raise CommandError(f"no model {args[1]}")
            mesh = self._free(args[2] if len(args) > 2 else model)
            self.meshes[mesh] = {}
            self._add_instance(mesh)
        elif name == "/add":
            self._add_instance(self._mesh(args[1]), args[2] if len(args) > 2 else None)
        elif name == "/delete" and args[0] == "mesh":
            del self.meshes[self._mesh(args[1])]
        elif name == "/delete":
            mesh, instance = self._instance(args[1])
            del self.meshes[mesh][instance]
        elif name == "/rename":
            try:
                mesh = self._mesh(args[0])
                self.meshes = {(self._free(args[1]) if m == mesh else m): i for m, i in self.meshes.items()}
            except CommandError:
                mesh, instance = self._instance(args[0])
                self.meshes[mesh] = {(self._free(args[1]) if i == instance else i): p
                                     for i, p in self.meshes[mesh].items()}
        else:
            self._place(name, args)
        return True

    def _place(self, name, args):
        mesh, instance = self._instance(args[0])
        placement = self.meshes[mesh][instance]
        values = [float(a) for a in args[1:]]
        if name == "/matrix":
            placement["matrix"] = values[:12]
            return
        if len(values) == 1:
            values *= 3
        if name == "/position":
            placement["position"] = values
        elif name == "/move":
            placement["position"] = [a + b for a, b in zip(placement["position"], values)]
        elif name == "/rotation":
            placement["rotation"] = _rotation(values)
        elif name == "/rotate":
            placement["rotation"] = _matmul(_rotation(values), placement["rotation"])
        elif name in ("/scale", "/resize"):
            if any(abs(v) < 1e-4 for v in values):
                raise CommandError("scale 0")
            old = placement["scale"] if name == "/resize" else [1.0] * 3
            placement["scale"] = [a * b for a, b in zip(old, values)]
        else:
            raise CommandError(f"unknown command {name}")

    # --- comparison ---
    def instances(self):
        return {i: p for m in self.meshes.values() for i, p in m.items()}

    def same(self, other):
        if {m: set(i) for m, i in self.meshes.items()} != {m: set(i) for m, i in other.meshes.items()}:
            return False
        mine, others = self.instances(), other.instances()
        return all(_close(mine[name], others[name]) for name in mine)


def _numbers(placement):
    if placement["matrix"] is not None:
        return placement["matrix"]
    return [*placement["position"], *placement["scale"], *(v for row in placement["rotation"] for v in row)]


def _close(a, b):
    x, y = _numbers(a), _numbers(b)
    return len(x) == len(y) and all(abs(p - q) < 1e-3 for p, q in zip(x, y))


def build(models, commands):
    scene = Scene(models)
    for command in commands:
        scene.run(command)
    return scene


def judge(case, scene_commands, models, result):
    """`result`: the scene after the answer. Returns ok, refused, wrong or wrong_delete."""
    start = build(models, scene_commands)
    unchanged = result.same(start)
    if "query" in case:
        if not unchanged:
            return "wrong"
        if any(q.lower() in result.queries for q in case["query"]):
            return "ok"
        return "wrong_query" if result.queries else "refused"
    if "about" in case:
        about = case["about"]
        placement = result.instances().get(about["object"])
        if placement is not None:
            values = placement[about["part"]]
            inside = all(lo - 1e-6 <= v <= hi + 1e-6 for lo, v, hi in zip(about["min"], values, about["max"]))
            expected = copy.deepcopy(start)
            expected.instances()[about["object"]][about["part"]] = values
            if inside and expected.same(result):
                return "ok"
        accepted = [start]
    else:
        accepted = []
        for commands in case["accept"]:
            scene = build(models, scene_commands)
            for command in [] if commands == "none" else commands:
                scene.run(command)
            accepted.append(scene)
            if scene.same(result):
                return "ok"
    if unchanged:
        return "refused"
    lost = set(start.instances()) - set(result.instances())
    lost_meshes = set(start.meshes) - set(result.meshes)
    renamed = len(result.instances()) >= len(start.instances()) and len(result.meshes) >= len(start.meshes)
    if not renamed and any(True for _ in lost | lost_meshes):
        # Deleted is only wrong when no accepted end deletes as much.
        if not any(lost <= set(start.instances()) - set(a.instances())
                   and lost_meshes <= set(start.meshes) - set(a.meshes) for a in accepted):
            return "wrong_delete"
    return "wrong"
