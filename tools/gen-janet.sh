#!/usr/bin/env bash
# Regenerate components/janet/{janet.c,janet.h} from a Janet tag with our janetconf.h.
# The boot image inside janet.c depends on the feature flags, so rerun this after editing janetconf.h.
set -euo pipefail
tag="${1:-v1.43.1}"
root="$(cd "$(dirname "$0")/.." && pwd)"
dst="$root/components/janet"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

git -c advice.detachedHead=false clone -q --depth 1 --branch "$tag" https://github.com/janet-lang/janet.git "$work/janet"
cp "$dst/janetconf.h" "$work/janet/src/conf/janetconf.h"
make -C "$work/janet" -j"$(getconf _NPROCESSORS_ONLN)" build/c/janet.c >/dev/null
cp "$work/janet/build/c/janet.c" "$dst/janet.c"
cp "$work/janet/src/include/janet.h" "$dst/janet.h"
cp "$work/janet/LICENSE" "$dst/LICENSE"
echo "$tag $(git -C "$work/janet" rev-parse HEAD)" > "$dst/VERSION"
echo "generated from $(cat "$dst/VERSION")"
