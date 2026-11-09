#!/bin/sh
set -eu

if [ -n "${PROJECT_DIR:-}" ]; then
    project_root=$(CDPATH= cd -- "$PROJECT_DIR" && pwd)
else
    project_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
fi

build_root=${BUILD_ROOT:-"$project_root/build-all"}
screenshot_dir=${SCREENSHOT_DIR:-"$project_root/screenshots/platform-test"}
input_file=${1:-"$project_root/src/runtime/editor_input.cpp"}

if [ -z "${DISPLAY:-}" ]; then
    printf '%s\n' 'An X11 DISPLAY is required for the Linux replay.' >&2
    exit 2
fi
for tool in wine winepath compare identify; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'Required tool not found: %s\n' "$tool" >&2
        exit 2
    fi
done
if [ ! -f "$input_file" ]; then
    printf 'Replay input file not found: %s\n' "$input_file" >&2
    exit 2
fi
case "$input_file" in
    /*) ;;
    *) input_file="$project_root/$input_file" ;;
esac

linux_replay="$build_root/linux/editor_ui_replay"
windows_replay="$build_root/windows/editor_ui_replay.exe"
linux_replay_dir="$screenshot_dir/ui-replay/linux"
windows_replay_dir="$screenshot_dir/ui-replay/windows"

printf '%s\n' 'Building both platforms and running native plus injected Win32 tests...'
BUILD_ROOT="$build_root" BUILD_WINDOWS=1 "$project_root/scripts/build-all.sh"
if [ ! -x "$linux_replay" ] || [ ! -f "$windows_replay" ]; then
    printf '%s\n' 'Expected Linux and Windows UI replay binaries were not produced.' >&2
    exit 1
fi

windows_input_path=$(winepath -w "$input_file")
windows_replay_path=$(winepath -w "$windows_replay")
windows_replay_dir_path=$(winepath -w "$windows_replay_dir")
mkdir -p "$linux_replay_dir" "$windows_replay_dir"

printf '%s\n' 'Replaying typing, menu clicks, and scrolling on X11...'
"$linux_replay" "$input_file" "$linux_replay_dir"
printf '%s\n' 'Replaying typing, menu clicks, and scrolling on Windows under Wine...'
WINEDEBUG=${WINEDEBUG:-fixme-all} wine "$windows_replay_path" \
    "$windows_input_path" "$windows_replay_dir_path"

compare_pair() {
    left=$1
    right=$2
    label=$3
    left_dimensions=$(identify -format '%wx%h' "$left")
    right_dimensions=$(identify -format '%wx%h' "$right")
    if [ "$left_dimensions" != "$right_dimensions" ]; then
        printf '%s dimensions differ: X11=%s Windows=%s\n' \
            "$label" "$left_dimensions" "$right_dimensions" >&2
        exit 1
    fi

    if pixel_difference=$(compare -metric AE "$left" "$right" null: 2>&1); then
        :
    else
        compare_status=$?
        if [ "$compare_status" -ne 1 ]; then
            printf 'Image comparison failed for %s: %s\n' "$label" "$pixel_difference" >&2
            exit "$compare_status"
        fi
    fi
    if [ "$pixel_difference" != "0 (0)" ]; then
        printf '%s differs: %s pixels (dimensions %s)\n' \
            "$label" "$pixel_difference" "$left_dimensions" >&2
        exit 1
    fi
    printf '%s matches: %s, zero differing pixels.\n' "$label" "$left_dimensions"
}

for frame in 00-initial 01-typed 02-view-menu 03-line-numbers 04-vertical-scroll 05-vertical-scroll-up 06-caret-blink-after-scroll 07-horizontal-scroll; do
    compare_pair "$linux_replay_dir/$frame.ppm" "$windows_replay_dir/$frame.ppm" "$frame"
done

if command -v magick >/dev/null 2>&1; then
    for frame in 00-initial 01-typed 02-view-menu 03-line-numbers 04-vertical-scroll 05-vertical-scroll-up 06-caret-blink-after-scroll 07-horizontal-scroll; do
        magick "$linux_replay_dir/$frame.ppm" "$linux_replay_dir/$frame.png"
        magick "$windows_replay_dir/$frame.ppm" "$windows_replay_dir/$frame.png"
    done
elif command -v convert >/dev/null 2>&1; then
    for frame in 00-initial 01-typed 02-view-menu 03-line-numbers 04-vertical-scroll 05-vertical-scroll-up 06-caret-blink-after-scroll 07-horizontal-scroll; do
        convert "$linux_replay_dir/$frame.ppm" "$linux_replay_dir/$frame.png"
        convert "$windows_replay_dir/$frame.ppm" "$windows_replay_dir/$frame.png"
    done
fi

printf 'Artifacts: %s\n' "$screenshot_dir"