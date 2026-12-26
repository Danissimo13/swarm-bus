#!/bin/sh
set -eu

repo="Danissimo13/swarm-bus"
target="${SWARM_BUS_BIN:-$HOME/.local/bin}"
source_dir=$(cd "$(dirname "$0")" 2>/dev/null && pwd || pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

asset_name() {
  case "$(uname -s)-$(uname -m)" in
    Darwin-*) echo swarm-bus-macos-universal.tar.gz ;;
    Linux-x86_64) echo swarm-bus-linux-x64.tar.gz ;;
    Linux-aarch64 | Linux-arm64) echo swarm-bus-linux-arm64.tar.gz ;;
    *) echo "Unsupported system: $(uname -s) $(uname -m)" >&2; exit 1 ;;
  esac
}

download() {
  asset=$(asset_name)
  if command -v gh >/dev/null 2>&1 && gh release download --repo "$repo" --pattern "$asset" --dir "$work" 2>/dev/null; then
    :
  else
    curl -fsSL "https://github.com/$repo/releases/latest/download/$asset" -o "$work/$asset" || {
      echo "Cannot download $asset. If the repository is private, install gh and run: gh auth login" >&2
      exit 1
    }
  fi
  tar -xzf "$work/$asset" -C "$work"
}

build() {
  command -v cmake >/dev/null 2>&1 || { echo "Building needs cmake and a C++20 compiler" >&2; exit 1; }
  cmake -S "$source_dir" -B "$source_dir/build" -DCMAKE_BUILD_TYPE=Release
  cmake --build "$source_dir/build" --target swarm-bus --parallel 4
  cp "$source_dir/build/swarm-bus" "$work/swarm-bus"
}

if [ -f "$source_dir/src/interface/main.cpp" ]; then build; else download; fi

mkdir -p "$target"
if [ -x "$target/swarm-bus" ]; then "$target/swarm-bus" stop || true; fi
mv -f "$work/swarm-bus" "$target/swarm-bus"
chmod +x "$target/swarm-bus"

case ":$PATH:" in
  *":$target:"*) ;;
  *) echo "Add $target to PATH to use swarm-bus from a terminal" ;;
esac

"$target/swarm-bus" setup "$@"
