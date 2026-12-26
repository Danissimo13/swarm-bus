# swarm-bus

Local message bus that lets coding agents on one machine coordinate. C++20, ZeroMQ, SQLite, embedded web UI.

## Rules

- Clean code: small functions, intention-revealing names, no dead code.
- No comments in code. Rename or extract until the code explains itself.
- Architecture follows DDD. Dependencies point inwards only.
- Few tests: cover domain rules and one end-to-end path. Do not test getters, glue or frameworks.

## Layers

| Folder | Holds | May depend on |
| --- | --- | --- |
| `src/domain` | Entities, aggregates, policies. No I/O, JSON or sockets | standard library |
| `src/application` | Use cases and ports | domain |
| `src/infrastructure` | ZeroMQ, SQLite, HTTP, filesystem, processes | application, domain |
| `src/interface` | CLI, MCP server, agent hooks, provider setup | all of the above |
| `web` | Static UI embedded into the binary at build time | HTTP API only |

## Language

- **Bus**: one per project (git repository, shared by its worktrees) plus one `global` per computer.
- **Agent**: a coding agent or subagent connected to a project bus.
- **Work**: a declared piece of work with claimed `paths`, things it `provides` and things it `needs`.
- **Goal**: the wider aim of a work. Works with similar goals are suggested to cooperate.
- **Proposal**: a request to split another agent's work. Accepting it forms a **team** and hands paths over.
- **Open task**: work with status `offered` and no owner. Any agent may take it.
- **Note**: a decision shared with all agents of a project.
- **Job**: a heavy command (test, build, deploy) waiting for or holding a machine slot.
- **Message**: `user`, `agent`, `notice` (bus to one agent) or `event` (visible in UI only, never sent to agents).

## Commands

```
cmake --preset release && cmake --build --preset release
ctest --preset release
```

Set `SWARM_BUS_HOME` to a temporary folder to run without touching the real state.
