# Contract: Model Process

## Command line

```text
llama-server --model <file> --ctx-size 4096 --parallel 1 --host 127.0.0.1 --port <free port> --api-key <random>
  --no-ui --offline --no-mmproj --reasoning off --reasoning-budget 0 --fit off --cache-ram 0
  --device <VulkanN> --n-gpu-layers all        (CPU: --device none --n-gpu-layers 0)
```

`llama-server --list-devices` gives the names `VulkanN`; they are matched by GPU name.

## Requests

| Request | Use |
|---------|-----|
| `GET /v1/models` with the key | the server on this port is ours |
| `GET /health` | 200: the model is loaded |
| `POST /v1/chat/completions` | `messages`, `temperature` 0, `max_tokens`, `cache_prompt`, `response_format` with the schema |

Used of the answer: `choices[0].message.content`, `finish_reason`, `timings.prompt_n` and `predicted_n`.

## Failures

| What happens | Reaction |
|--------------|----------|
| "couldn't bind" | another port, three attempts |
| the GPU has too little memory, or is unknown to the server | CPU, with a message |
| the model file is damaged | error, no attempt with the CPU |
| no answer in 60 s, not loaded in 180 s, connection lost, process ended | the process is ended; error; the next sentence starts it again |
| unused for 5 minutes | the process is ended |

The output of the server goes to a file in the temporary folder that is deleted when the process ends. When
loading fails, its last lines are in the viewer's log.
