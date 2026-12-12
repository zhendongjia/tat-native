#!/usr/bin/env bash
# From MSYS2 UCRT64: bash promo/render.sh /d/TATNative/promo-work/repro
# Requires the app's build dependencies plus FFmpeg, NumPy and SciPy.
# Use a dedicated work directory. Reruns replace its generated assets.
set -euo pipefail

if [[ ${MSYSTEM:-} != UCRT64 || $# != 1 || -z ${1:-} ]]; then
    printf 'Usage (MSYS2 UCRT64): bash %s WORK_DIR\n' "$0" >&2
    exit 2
fi
export PYTHONUTF8=1
export QT_QPA_PLATFORM=offscreen
src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && cygpath -am .)
work=$(cygpath -au -- "$1")
mkdir -p -- "$work"
cd -- "$work"

for tool in cmake ninja python ffmpeg ffprobe; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
python -c 'import numpy, scipy'
printf 'Rendering to %s\n' "$(cygpath -aw .)"

build() {
    cmake -S "$src/$1" -B "$2" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$2" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-8}" --target "$3"
}

build capture capture-build tat-capture
./capture-build/tat-capture.exe "$(cygpath -aw shots)"
python "$src/sample.py" thread-example.zip
python "$src/film/score.py" score.wav

build film motion motion
./motion/motion.exe --art
./motion/motion.exe --proof
./motion/motion.exe | ffmpeg -hide_banner -loglevel warning -y \
    -f rawvideo -pix_fmt bgra -s:v 1920x1080 -framerate 30 -i pipe:0 \
    -i score.wav -map 0:v -map 1:a \
    -vf 'scale=in_range=pc:out_range=tv:out_color_matrix=bt709,format=yuv420p' \
    -colorspace bt709 -color_primaries bt709 -color_trc bt709 \
    -c:v libx264 -threads 8 -preset medium -crf 16 -g 60 \
    -c:a aac -b:a 192k -movflags +faststart \
    -metadata title='TAT Native · 从千万行日志中锁定关键线程' tat-native.mp4

# A cleanly closed but short rawvideo stream can still produce a playable file.
ffprobe -v error -show_streams -of json tat-native.mp4 | python -c '
import json, sys
streams = {s["codec_type"]: s for s in json.load(sys.stdin)["streams"]}
video, audio = streams["video"], streams["audio"]
for stream, fields in [
    (video, dict(width=1920, height=1080, codec_name="h264", pix_fmt="yuv420p",
                 color_space="bt709", avg_frame_rate="30/1", nb_frames="1200")),
    (audio, dict(codec_name="aac", channels=2, sample_rate="48000")),
]:
    for key, expected in fields.items():
        if stream.get(key) != expected:
            raise SystemExit(f"Invalid {key}: expected {expected}, got {stream.get(key)}")
    if abs(float(stream["duration"]) - 40) > 0.025:
        raise SystemExit("Expected a 40-second stream")
'
sha256sum shots/{all,filtered,compare,edit}.png score.wav stack.png preview.png \
    poster.jpg thread-example.zip tat-native.mp4
