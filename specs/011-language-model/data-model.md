# Data Model: Ordinary Sentences in the Assistant

## Language model

| Type | Content |
|------|---------|
| `language::ModelFile` | name, note, size, installed, downloadable |
| `language::Engine` | server program, model file, device. Another engine means another process. |
| `language::Question` | engine, turns (role and text), schema, longest answer |
| `LanguageModel::Event` | `LoadStarted`, `Loaded`, `Answered`, `Failed`, `Released` |

## States of a sentence (`SentenceChat::State`)

```text
Idle -> Waiting -> Thinking -> (Loading -> Thinking) -> Running -> Idle
             \________\___________\__ Stop, failure or refusal ______/
```

- *Waiting*: earlier operations are not finished; the names of the scene would be out of date.
- *Running*: the batch, which can include loading a 3D model. It cannot be stopped.

## States of the setup (`LanguageSetup::State`)

```text
Idle -> Downloading (server) -> Unpacking -> Downloading (model) -> Idle
              \____________________\_______________\__> Failed
```

## Operations

| Type | Change |
|------|--------|
| `AddObject{model, name}` | new: becomes `AddMesh` or `AddInstance`, depending on what is loaded |
| `kNewestInstance` | new: reference to the instance that the same batch added last |
| `Step{operation, result}` | one operation of a batch, with the names that references stood for |
| `ChangeUndone.changes` | number of changes that one undo took back |
| `UndoStep.group` | changes with the same group are taken back together |
