"""ctypes bindings for the x64 MaaProtoInput loader."""
from __future__ import annotations

import ctypes as ct
import os
from enum import IntEnum, IntFlag
from pathlib import Path

_ABI_VERSION = 1


class MaaProtoFeatureFlags(IntFlag):
    NONE = 0
    SEND_RAW_INPUT = 1 << 0
    SEND_WINDOW_MESSAGES = 1 << 1
    SEND_POINTER_MESSAGES = 1 << 2
    MESSAGE_SUB_WINDOWS = 1 << 3
    FAKE_FOCUS = 1 << 4
    FOCUS_MESSAGE_LOOP = 1 << 5
    PROTECT_DESKTOP_CURSOR = 1 << 6
    BLOCK_EXTERNAL_INPUT = 1 << 7
    FAKE_CLIP_CURSOR = 1 << 8
    AUTO_DPI_SCALE = 1 << 9
    BLOCK_CLIENT_MOUSE_ACTIVATE = 1 << 10
    DEFAULT = (SEND_RAW_INPUT | SEND_WINDOW_MESSAGES | FAKE_FOCUS |
               PROTECT_DESKTOP_CURSOR | BLOCK_EXTERNAL_INPUT | FAKE_CLIP_CURSOR |
               AUTO_DPI_SCALE)


class MaaProtoMouseButton(IntEnum):
    LEFT = 0
    RIGHT = 1
    MIDDLE = 2
    X1 = 3
    X2 = 4


_u8, _u32, _i32, _u64 = ct.c_uint8, ct.c_uint32, ct.c_int32, ct.c_uint64


class MaaProtoConfig(ct.Structure):
    _fields_ = [
        ("struct_size", _u32), ("flags", _u32), ("focus_loop_interval_ms", _i32),
        ("input_width", _i32), ("input_height", _i32),
    ]

    def __init__(self, flags=MaaProtoFeatureFlags.DEFAULT, focus_loop_interval_ms=50,
                 input_width=0, input_height=0):
        super().__init__(ct.sizeof(type(self)), flags, focus_loop_interval_ms,
                         input_width, input_height)


class MaaProtoStatus(ct.Structure):
    _fields_ = [
        ("struct_size", _u32), ("connected", _u8), ("session_active", _u8),
        ("raw_input_mouse_subscribed", _u8), ("raw_input_keyboard_subscribed", _u8),
        ("target_pid", _u32), ("target_hwnd", _u64),
        ("client_width", _i32), ("client_height", _i32),
        ("physical_width", _i32), ("physical_height", _i32),
        ("virtual_mouse_x", _i32), ("virtual_mouse_y", _i32),
        ("pressed_mouse_buttons_mask", _u32), ("active_flags", _u32),
        ("synthesized_events_count", _u64),
    ]

    def __init__(self):
        super().__init__(ct.sizeof(type(self)))


def _load(runtime_dir, dll_path):
    name = "ProtoInputLoader64.dll"
    path = dll_path or (Path(runtime_dir) / name if runtime_dir else name)
    dll = ct.CDLL(str(Path(path).resolve()) if runtime_dir or dll_path else name)

    def bind(name, result, *args):
        fn = getattr(dll, "MaaProtoInput_" + name)
        fn.argtypes = list(args)
        fn.restype = result

    try:
        bind("GetAbiVersion", _u32)
    except AttributeError as exc:
        raise RuntimeError("MaaProtoInput loader has no ABI version export") from exc
    version = dll.MaaProtoInput_GetAbiVersion()
    if version != _ABI_VERSION:
        raise RuntimeError(f"MaaProtoInput ABI mismatch: expected {_ABI_VERSION}, got {version}")

    config = ct.POINTER(MaaProtoConfig)
    bind("GetDefaultConfig", None, config)
    bind("AttachWindow", _u32, ct.c_void_p, ct.c_wchar_p, config)
    bind("GetLastError", ct.c_char_p)
    bind("GetStatus", _u8, _u32, ct.POINTER(MaaProtoStatus))
    bind("UpdateConfig", _u8, _u32, config)
    bind("InputText", _u8, _u32, ct.c_char_p)
    for name, count in {
        "Detach": 0, "IsConnected": 0, "MoveCursor": 2, "TouchDown": 4,
        "TouchMove": 4, "TouchUp": 1, "Click": 4, "Swipe": 6, "Scroll": 2,
        "RelativeMove": 2, "KeyDown": 1, "KeyUp": 1, "ClickKey": 2,
    }.items():
        bind(name, _u8, _u32, *([_i32] * count))
    return dll


def _error(dll):
    return (dll.MaaProtoInput_GetLastError() or b"MaaProtoInput call failed").decode("utf-8", "replace")


class MaaProtoSession:
    """Use with MaaProtoSession.attach(hwnd, runtime_dir=...) as session."""

    def __init__(self, dll, handle):
        self._dll = dll
        self.handle = handle

    @classmethod
    def attach(cls, hwnd: int, runtime_dir: str | os.PathLike | None = None,
               config: MaaProtoConfig | None = None, *, flags=None,
               focus_loop_interval_ms=None, input_width=None, input_height=None,
               dll_path=None) -> MaaProtoSession:
        if not 0 < hwnd < 1 << 64:
            raise ValueError("Expected a nonzero HWND")
        dll = _load(runtime_dir, dll_path)
        if config is None:
            cfg = MaaProtoConfig()
            dll.MaaProtoInput_GetDefaultConfig(ct.byref(cfg))
        else:
            cfg = MaaProtoConfig.from_buffer_copy(config)
        for key, value in (("flags", flags), ("focus_loop_interval_ms", focus_loop_interval_ms),
                           ("input_width", input_width), ("input_height", input_height)):
            if value is not None:
                setattr(cfg, key, value)
        handle = dll.MaaProtoInput_AttachWindow(hwnd, str(runtime_dir) if runtime_dir else None, ct.byref(cfg))
        if not handle:
            raise RuntimeError(_error(dll))
        return cls(dll, handle)

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def __del__(self):
        self.close()

    def close(self) -> bool:
        handle, self.handle = self.handle, 0
        return not handle or bool(self._dll.MaaProtoInput_Detach(handle))

    detach = close

    def _call(self, name, *args) -> bool:
        return bool(self.handle and getattr(self._dll, "MaaProtoInput_" + name)(self.handle, *args))

    def get_last_error(self) -> str:
        return _error(self._dll)

    def is_connected(self) -> bool:
        return self._call("IsConnected")

    def update_config(self, config: MaaProtoConfig) -> bool:
        return self._call("UpdateConfig", ct.byref(config))

    def get_status(self) -> MaaProtoStatus:
        status = MaaProtoStatus()
        if not self._call("GetStatus", ct.byref(status)):
            raise RuntimeError(self.get_last_error() if self.handle else "Session is closed")
        return status

    def move_cursor(self, x, y):
        return self._call("MoveCursor", x, y)

    def touch_down(self, contact, x, y, pressure=0):
        return self._call("TouchDown", contact, x, y, pressure)

    def touch_move(self, contact, x, y, pressure=0):
        return self._call("TouchMove", contact, x, y, pressure)

    def touch_up(self, contact):
        return self._call("TouchUp", contact)

    def click(self, x, y, contact=MaaProtoMouseButton.LEFT, hold_ms=25):
        return self._call("Click", x, y, contact, hold_ms)

    def swipe(self, x1, y1, x2, y2, duration_ms, contact=MaaProtoMouseButton.LEFT):
        return self._call("Swipe", x1, y1, x2, y2, duration_ms, contact)

    def scroll(self, dx, dy):
        return self._call("Scroll", dx, dy)

    def relative_move(self, dx, dy):
        return self._call("RelativeMove", dx, dy)

    def key_down(self, keycode):
        return self._call("KeyDown", keycode)

    def key_up(self, keycode):
        return self._call("KeyUp", keycode)

    def click_key(self, keycode, hold_ms=25):
        return self._call("ClickKey", keycode, hold_ms)

    def input_text(self, text: str):
        if "\0" in text:
            raise ValueError("Embedded NUL in text")
        return self._call("InputText", text.encode("utf-8"))
