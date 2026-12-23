# Research: Ordinary Sentences in the Assistant

## R1 Which model

**Decision**: see [model-comparison.md](model-comparison.md).

## R2 How the answer is constrained

**Decision**: one JSON object that follows a schema (`response_format: json_schema`), not tool calls.

- `llama-server` turns the schema into a grammar, so the answer is always valid JSON with known operations.
- Tool calls use the format of each model family. They were slower, and their quality was no better for most models.
- Names are free strings and not a list of allowed names. With a list the model is forced to choose an existing
  object for "delete the dragon", which is the worst mistake possible here.

## R3 How the model runs

**Decision**: the official release of llama.cpp, build b13368 (Vulkan, MIT), as a child process.

- A separate process keeps a crash or an out-of-memory error of the model away from the viewer, and ending it
  frees all its memory at once.
- Vulkan works on every GPU that the viewer supports. The CUDA and HIP builds need more files and drivers.
- Alternative: linking the library. Rejected: whisper.cpp already brings another version of ggml, and an abort
  in ggml ends the program that contains it.

## R4 The process ends with the viewer

**Windows**: a job object with `KILL_ON_JOB_CLOSE`. The viewer holds the only handle; the system closes it in
every way a process can end. The child is put into the job when it is created
(`PROC_THREAD_ATTRIBUTE_JOB_LIST`), so there is no moment in which it is outside.

**Linux**: `PR_SET_PDEATHSIG` with `SIGKILL` in the child before `exec`. The signal is sent when the *thread*
that started the child ends, so the server is started by the worker thread that lives as long as the server.

## R5 Address and access

The viewer asks the system for a free port and passes it to the server. Another program can take it in
between: the server then ends with "couldn't bind" and is started again with another port, three times at most.
The server listens on 127.0.0.1 and wants a random key of 128 bits. The viewer asks for `/v1/models` with the key
before it trusts the port, so another program is not taken for the server. Two viewers have two servers.

The key is on the command line, which other programs of the same user can read. They could also read the
memory of the viewer; the key is against web pages and other users.

## R6 Settings of the server

`--ctx-size 4096 --parallel 1` limits the memory. `--reasoning off` skips thinking; Gemma
sometimes thinks nevertheless (once for 10 s), which `--reasoning-budget 0` ends. `--fit off` makes the server fail
instead of moving a part of the model to the CPU without a word. `--cache-ram 0` keeps no old conversations
in RAM. `--no-ui --offline --no-mmproj` turn off what is not used. The instructions are the same for each
sentence and stay in the server's cache, so only the names and the sentence are read again.

## R7 Several operations in one sentence

- One batch: it runs without other operations in between and is one step for `/undo`.
- After a failure the earlier operations stay. Taking them back automatically would hide what happened, and
  `/undo` does it with one command.
- A partial answer ("add a cube and make it red") changes nothing: the user did not ask for half of it.
- The model names a new instance by its model, because it cannot know the name that the viewer will give.
- "Delete the hare" with two hares is decided by the viewer, not by the model: the model writes the name of the
  mesh, and the viewer finds more than one instance. Asked to notice this itself, the model deleted one or both.
- An answer with more than five undos is refused as unclear: a small model once answered "take it back" with nine.

## R8 Large scenes

The instructions take about 1900 tokens and the answer up to 700 of 4096. The names get at most about
4 KB of text. Series of names such as `cube_1` to `cube_500` are written as a range. When that is not enough, the
rest is counted ("and 40 more") and a refusal mentions it. Text commands always know every name.

## R9 Files

Downloaded with the system's `curl` as in feature 008, unpacked with the system's `tar` (Windows has both since
version 1803). SHA-256 is checked before a file gets its final name. The archive is unpacked into a
temporary folder that is then renamed, so a half-unpacked program is never started.
