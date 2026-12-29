"""Minimal MaaProtoInput example using MaaFramework's official Python binding."""
from __future__ import annotations

import argparse
from pathlib import Path
import sys

from maa.controller import CustomController


def main() -> int:
    parser = argparse.ArgumentParser(description="Connect to a background window via MaaProtoInput.")
    parser.add_argument(
        "--plugin",
        default="controllers/MaaProtoController.dll",
        help="Path to MaaProtoController.dll (relative to project root or absolute).",
    )
    parser.add_argument("--config", default="config/default.json", help="Base JSON config path.")
    parser.add_argument("--title", help="Exact target window title.")
    parser.add_argument("--title-contains", help="Case-insensitive target window title substring.")
    parser.add_argument("--class-name", help="Target window class name.")
    parser.add_argument("--process", help="Target process executable name (e.g. Game.exe).")
    parser.add_argument("--hwnd", help="Target HWND (0x... or decimal integer).")
    parser.add_argument("--detach-on-inactive", action="store_true", help="Release input hooks when Tasker is idle.")
    args = parser.parse_args()

    config: dict = {
        "config_path": args.config,
        "controller": {"detach_on_inactive": args.detach_on_inactive},
    }
    target: dict = {}
    if args.hwnd:
        target["hwnd"] = args.hwnd
    else:
        if args.title:
            target["window_title"] = args.title
        if args.title_contains:
            target["window_title_contains"] = args.title_contains
        if args.class_name:
            target["class_name"] = args.class_name
        if args.process:
            target["process_name"] = args.process
    if target:
        config["target"] = target

    controller = CustomController.from_library(Path(args.plugin).resolve(), config)
    if not controller.post_connection().wait().succeeded:
        print("Connection failed:", controller.info, file=sys.stderr)
        return 1

    print("Connected:", controller.info)
    job = controller.post_screencap().wait()
    if not job.succeeded:
        print("Screencap failed:", controller.info, file=sys.stderr)
        return 1

    img = controller.cached_image
    print(f"Captured frame: {img.shape[1]}x{img.shape[0]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
