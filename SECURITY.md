# Security

## Reporting a problem

Please do not open a public issue. Use **Report a vulnerability** on the
[Security tab](https://github.com/Danissimo13/swarm-bus/security) of the repository. Include the version, the system
and the steps to reproduce.

Fixes go into the latest version only.

## What to know

- The bus listens on `127.0.0.1` only. `swarm-bus config lan on` opens the web UI, and nothing else, to the local network.
- Commands and the web UI's data need a random access token, stored in `~/.swarm-bus/config.json`.
- The token is part of the address printed by `swarm-bus ui`. Anyone who has it can send instructions to your agents,
  so do not share the address or a screenshot of it.
- Web traffic is plain HTTP. Use the LAN option only in networks you trust.
- The bus coordinates agents that cooperate. It is not a sandbox: programs running under your user can read the token,
  and an agent can ignore the bus.
- Messages, work titles and command lines are stored unencrypted in `~/.swarm-bus/bus.db`. Do not put secrets in them.
