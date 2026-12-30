#!/usr/bin/env bash
set -euo pipefail

dir="${1:?用法: $0 <目录>}"
# Git Bash 下未加引号的反斜杠会被吃掉；统一成 '/' 以便识别 Windows 路径。
dir="${dir//\\//}"

if [[ ! -d "$dir" ]]; then
    echo "目录不存在: $dir" >&2
    exit 1
fi

if ! command -v ffmpeg >/dev/null 2>&1; then
    echo "找不到 ffmpeg" >&2
    exit 1
fi

files=()
while IFS= read -r -d '' src; do
    files+=("$src")
done < <(find "$dir" -type f \( -iname '*.exr' \) -print0)

if (( ${#files[@]} == 0 )); then
    echo "目录里没有 EXR: $dir" >&2
    exit 1
fi

for src in "${files[@]}"; do
    dst="${src%.*}.png"
    echo "ffmpeg $src -> $dst"
    ffmpeg -y -i "$src" -vf "scale=4096:4096:flags=lanczos,format=rgba" -update 1 "$dst"
done
