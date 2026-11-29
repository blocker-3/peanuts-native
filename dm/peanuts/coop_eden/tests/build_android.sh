#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Peanuts Native contributors
# Builds t_coop_eden for Android with the NDK: build_android.sh <output folder> [abi: x86_64 (default) | arm64-v8a] [api: 30]
# The NDK comes from $ANDROID_NDK_HOME, else $ANDROID_NDK_ROOT, else the newest folder in $ANDROID_SDK_ROOT/ndk (or $LOCALAPPDATA/Android/Sdk/ndk).
# ENet and the zstd decompressor are compiled from dm/third_party as android/host/CMakeLists.txt does.
set -euo pipefail
out=${1:?usage: build_android.sh <output folder> [x86_64|arm64-v8a] [api]}
abi=${2:-x86_64}
api=${3:-30}
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# a Windows clang needs Windows-style paths (Git Bash does not convert them when MSYS_NO_PATHCONV is set)
wp() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf %s "$1"; fi; }
mod=$(wp "$(cd "$here/.." && pwd)")
tp=$(wp "$(cd "$here/../../../third_party" && pwd)")
here=$(wp "$here")
case $abi in
  x86_64) triple=x86_64-linux-android ;;
  arm64-v8a|aarch64) triple=aarch64-linux-android ;;
  *) echo "unknown ABI: $abi" >&2; exit 2 ;;
esac
ndk=${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}
if [ -z "$ndk" ]; then
  sdk=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-${LOCALAPPDATA:+$LOCALAPPDATA/Android/Sdk}}}
  [ -n "$sdk" ] && ndk=$(ls -d "$sdk"/ndk/*/ 2>/dev/null | sort -V | tail -n 1)
fi
[ -n "$ndk" ] && [ -d "$ndk" ] || { echo "no NDK found: set ANDROID_NDK_HOME" >&2; exit 2; }
bin=$(ls -d "$ndk"/toolchains/llvm/prebuilt/*/bin | head -n 1)
cc="$bin/clang"; [ -x "$cc" ] || cc="$bin/clang.exe"
mkdir -p "$out"; out=$(wp "$out")
obj="$out/obj-$abi"; mkdir -p "$obj"
common=(--target=$triple$api -O1 -g -fPIE)
enet_defs=(-DHAS_FCNTL=1 -DHAS_POLL=1 -DHAS_GETADDRINFO=1 -DHAS_GETNAMEINFO=1 -DHAS_INET_PTON=1 -DHAS_INET_NTOP=1 -DHAS_MSGHDR_FLAGS=1 -DHAS_SOCKLEN_T=1)
objs=()
for f in callbacks compress host list packet peer protocol unix; do
  "$cc" "${common[@]}" "${enet_defs[@]}" -w -I"$tp/enet/include" -c "$tp/enet/$f.c" -o "$obj/enet_$f.o"; objs+=("$obj/enet_$f.o")
done
"$cc" "${common[@]}" -w -c "$tp/zstd/zstddeclib.c" -o "$obj/zstd.o"; objs+=("$obj/zstd.o")
for f in eden_wire eden_room eden_server coop_ldn coop_vnet; do
  "$cc" "${common[@]}" -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -I"$tp/enet/include" -c "$mod/$f.c" -o "$obj/$f.o"; objs+=("$obj/$f.o")
done
"$cc" "${common[@]}" -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -c "$here/t_coop_eden.c" -o "$obj/t_coop_eden.o"; objs+=("$obj/t_coop_eden.o")
"$cc" --target=$triple$api -pie "${objs[@]}" -o "$out/t_coop_eden-$abi"
echo "built $out/t_coop_eden-$abi"
