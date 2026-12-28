#!/usr/bin/env bash
# See LICENSE file in the project root for license information.

set -euo pipefail

os=$1
arch=$2
libc=$3
shift 3
case "$arch" in
  x86_i686|x86_core2) cpu=i686 ;;
  x86_64|x86_64_v[234]) cpu=x86_64 ;;
  arm64|apple-m1|apple-m2) cpu=aarch64 ;;
  armv6|armv6hf) cpu=arm ;;
  armv7|armv7hf) cpu=armv7 ;;
  mips|mips64) cpu=$arch ;;
  mipsle|mips64le) cpu=${arch%le}el ;;
  riscv64) cpu=riscv64gc ;;
  *) echo "Unsupported WebTTY architecture $arch" >&2; exit 1 ;;
esac
case "$os" in
  macos) target=$cpu-apple-darwin ;;
  windows) target=$cpu-pc-windows-gnullvm ;;
  linux)
    case "$libc" in
      musl) abi=musl ;;
      glibc) abi=gnu ;;
      *) echo "Unsupported WebTTY libc $libc" >&2; exit 1 ;;
    esac
    case "$arch" in
      armv6|armv7) abi+=eabi ;;
      armv6hf|armv7hf) abi+=eabihf ;;
      mips64*) abi+=abi64 ;;
    esac
    target=$cpu-unknown-linux-$abi
    ;;
  *) echo "Unsupported WebTTY platform $os" >&2; exit 1 ;;
esac

if [ "$#" -eq 0 ]; then
  echo "$target"
  exit 0
fi
export RSTREAM_WEBTTY_RUST_TARGET="$target"
# Tier 3 targets require a matching source distribution and build-std.
if [[ "$cpu" == mips* ]]; then
  export RUSTUP_TOOLCHAIN=nightly-2026-11-15
  if [[ "${RSTREAM_INSTALL_RUST_TARGET:-}" == 1 ]]; then
    rustup toolchain install "$RUSTUP_TOOLCHAIN" --profile minimal --component rust-src --no-self-update
  fi
elif [[ "${RSTREAM_INSTALL_RUST_TARGET:-}" == 1 ]]; then
  rustup target add "$target"
fi
exec "$@"
