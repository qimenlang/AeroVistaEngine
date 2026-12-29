#!/usr/bin/env bash
set -euo pipefail

dir="${1:?用法: $0 <目录>}"

if [[ ! -d "$dir" ]]; then
    echo "目录不存在: $dir" >&2
    exit 1
fi

if ! command -v ffmpeg >/dev/null 2>&1; then
    echo "找不到 ffmpeg" >&2
    exit 1
fi

shopt -s nullglob
files=()
for src in "$dir"/*; do
    [[ -f "$src" ]] || continue
    ext="${src##*.}"
    ext_lc="$(printf '%s' "$ext" | tr '[:upper:]' '[:lower:]')"
    [[ "$ext_lc" == "exr" ]] || continue
    files+=("$src")
done

if (( ${#files[@]} == 0 )); then
    echo "目录里没有 EXR: $dir" >&2
    exit 1
fi

for src in "${files[@]}"; do
    dst="${src%.*}.png"
    echo "ffmpeg $(basename "$src") -> $(basename "$dst")"
    ffmpeg -y -i "$src" -vf "scale=3072:3072:flags=lanczos,format=rgba" -update 1 "$dst"
done