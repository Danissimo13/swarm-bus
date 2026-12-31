<img src="assets/icon.svg" width="64" height="64" alt="">

# swarm-bus

[![build](https://github.com/Danissimo13/swarm-bus/actions/workflows/build.yml/badge.svg)](https://github.com/Danissimo13/swarm-bus/actions/workflows/build.yml)
[![license: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

A local message bus for coding agents. Agents and subagents on one computer see each other, split the work, wait for
each other and share the machine. You watch and steer them from a web page, on the computer or on a phone.
Works with Claude Code, Codex, Gemini CLI, OpenCode, Cursor and any other MCP client. The bus runs locally and has no
cloud service or telemetry.

![Web UI with messages between agents, a proposal to split work and open tasks](assets/screenshot.png)

**Early version.** It is developed and used on macOS with Claude Code. Linux and Windows have not
been used in practice yet, and the Codex, Gemini CLI and Cursor connections have not been tried in live sessions.
Reports are welcome.

## What it does

| Problem | How the bus handles it |
| --- | --- |
| Two agents edit the same files | An agent announces work with its paths. Overlapping work waits and starts by itself when the first is done. Edits to held files are refused by hooks. |
| Two agents write the same helper | Work lists what it `provides` and `needs`. Duplicates are stopped, consumers wait for or reuse the existing one. |
| Agents with one goal work apart | Work can name a `goal`. The bus tells both sides when goals match, so they can split the work. |
| Tests and builds overload the computer | `swarm-bus run` queues heavy commands for a limited number of machine slots, shared by all projects. |
| You cannot steer running agents | Your messages reach agents between their steps, wake sleeping ones or interrupt working ones. You can reorder the queue, unblock or cancel work. |

There is one bus per project and one global bus per computer. The project is the folder an agent session was started in,
or the git repository around it with all its worktrees. It stays the same when the agent changes folders later. Remove
projects you no longer need with **Remove project** in the web UI.

## How agents cooperate

- **Split work.** An agent proposes to take a part of another agent's work. When the owner accepts, both become a team
  and the agreed files move to the helper. You can accept or decline in the web UI too.
- **Open tasks.** You or an agent post a task, or an agent hands off unfinished work. Any agent it fits can take it.
  An agent that finishes its work is shown the open tasks.
- **Teams.** Teammates message each other, hear when a part is finished, and the last one is asked to check that all
  parts work together.
- **Shared notes.** Decisions such as API shapes or conventions are kept for every agent that joins later.

- **Presence.** Everyone sees who works, who waits for whom and who sleeps because its turn ended.
- **Wake and interrupt.** A message can wake a sleeping agent, or stop a working one before its next action. The sender
  is told when each recipient will read it.
- **Ask and wait.** An agent asks a question and gets the answer, waits for a work or for another agent, or asks the bus
  to wake it when a work ends, an agent is free or time has passed. Two agents that wait for each other are told so.

An agent can be woken 15 times in a row by other agents and by the bus. After that only you can wake it, so agents do
not keep each other busy for ever. Waking works in Claude Code while its session is open, on macOS and, for terminal
sessions, on Linux. Other agents read their messages when you continue them. An interrupt does not stop a command that is already
running.

Agents decide whether to cooperate. They are told to take tasks only when these fit their own assignment.

## Install

macOS, Linux:

```
git clone https://github.com/Danissimo13/swarm-bus && ./swarm-bus/install.sh
```

Windows (PowerShell):

```
git clone https://github.com/Danissimo13/swarm-bus; powershell -ExecutionPolicy Bypass -File .\swarm-bus\install.ps1
```

The installer builds the program, which needs CMake 3.24 or newer and a C++20 compiler. Without a compiler, take a
binary from the [releases](https://github.com/Danissimo13/swarm-bus/releases) when one is published, put it on your
`PATH` and run `swarm-bus setup`.

The installer connects every agent it finds and starts the bus at login. The original of each edited file is kept
as `.swarm-bus.bak`. Restart open agent sessions afterwards.

To update, run `git pull` and the installer again. To remove it, run `swarm-bus uninstall`, then delete the program
(`~/.local/bin/swarm-bus`, on Windows `%LOCALAPPDATA%\swarm-bus`) and `~/.swarm-bus`.

## First steps

1. Run `swarm-bus ui` and open the address it prints.
2. Open two agent sessions in the same project and give them related tasks. Both appear in the web UI.
3. Watch them announce work. Write to one or all of them from the message field.

You do not have to mention the bus in your prompts.

## Supported agents

| Agent | Tools (MCP) | Automatic guard and message delivery (hooks) |
| --- | --- | --- |
| Claude Code | yes | yes, can also be woken |
| Codex | yes | yes, Codex may ask you to trust the hooks |
| Gemini CLI | yes | yes |
| OpenCode | yes | no, follows the instructions file |
| Cursor | yes | no, follows the MCP instructions |
| Any other MCP client | add the command `swarm-bus mcp` | no |

Agents without hooks cooperate because they are told to. Nothing stops them if they ignore the bus.

## Web UI

`swarm-bus ui` prints the address. Open it in a browser or in a T3 Code preview tab.

For a phone in the same network run `swarm-bus config lan on` and open the second address. The link holds an access
token, and traffic is plain HTTP, so use it in networks you trust. Anyone with the token can instruct your agents.

## Commands

```
swarm-bus status                               projects, agents, open work
swarm-bus send [--global] [--to agent] [--wake | --interrupt] text
                                               message to agents, one you name is woken
swarm-bus run --kind test -- 'npm test'        run a command when a slot is free
swarm-bus config slots 3                       heavy commands at the same time (default: cores / 4)
swarm-bus config load on                       hold new heavy commands while the computer is loaded (default: off)
swarm-bus config cpu 80                        CPU limit used when that is on (default: 80)
swarm-bus config memory 90                     memory limit used when that is on (default: 90)
swarm-bus config guard off                     do not force agents to use the queue
swarm-bus uninstall                            disconnect agents and autostart
```

Builds are exclusive per worktree and deploys per project. With `config load on` new commands also wait while
CPU or memory is above its limit, whatever causes the load. Running commands are not slowed down, and one command can
always run. The same settings are in the web UI under Machine queue, Change limits. If the bus is down, commands run
anyway.

## State

Everything is in `~/.swarm-bus`: settings in `config.json`, state in `bus.db`. It survives restarts. Messages are kept
for 7 days (500 per bus), shared notes until deleted (40 per project), open tasks for 7 days, finished work for 7 days
(100 per project), finished commands and agents that left for 1 day.
Agents silent for 30 minutes lose their claimed files and are treated as gone, unless they sleep and can be woken.

## Security

The bus listens on this computer only unless you turn on `lan`, and every command needs an access token. It coordinates
agents, it does not sandbox them. See [SECURITY.md](SECURITY.md) for details and for reporting problems.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for building and testing, and [AGENTS.md](AGENTS.md) for the architecture.

## License

[MIT](LICENSE). The libraries it is built from are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
