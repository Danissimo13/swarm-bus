# Contributing

Bug reports and pull requests are welcome. For larger changes open an issue first, so we can agree on the approach.

## Build and test

You need CMake 3.24 or newer and a C++20 compiler (Clang, GCC 12 or newer, Visual Studio 2022). The first configuration
downloads the libraries.

```
cmake --preset release
cmake --build --preset release
ctest --preset release
```

Try your build without touching an installed swarm-bus. Set `SWARM_BUS_HOME` to an empty folder, and if the installed
bus is running, give the test one other `commandPort`, `eventPort` and `webPort` in `config.json` in that folder:

```
export SWARM_BUS_HOME=$(mktemp -d)
./build/swarm-bus status
```

`swarm-bus setup` edits the real settings of your agents even when `SWARM_BUS_HOME` is set.

## Code

[AGENTS.md](AGENTS.md) holds the rules, layers and vocabulary, for people and for coding agents. In short:

- Dependencies point inwards: `interface` → `infrastructure` → `application` → `domain`.
- No comments in code. Names explain it.
- Few tests, for domain rules and one end-to-end path.

## Pull requests

- One topic per pull request, with a short description of what changes for the user.
- Tests pass. CI builds macOS, Linux and Windows.
- Contributions are licensed under the [MIT License](LICENSE).

Report security problems as described in [SECURITY.md](SECURITY.md), not in issues.
