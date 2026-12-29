"""Compose MaaProtoInput with a BGR callable or a caller-owned Maa controller."""
from __future__ import annotations

from typing import TYPE_CHECKING, Any, Callable

from .core import MaaProtoConfig, MaaProtoSession

if TYPE_CHECKING:
    import numpy as np

try:
    from maa.controller import CustomController
except ModuleNotFoundError as exc:
    if exc.name != "maa":
        raise
    CustomController = object


class MaaProtoCustomController(CustomController):
    """Pass a connected capture controller configured for raw-size frames.

    Alternatively, provide a function returning a BGR ndarray. Call close()
    after outstanding Maa jobs finish. The capture provider stays caller-owned.
    """

    def __init__(self, hwnd: int, screencap: Callable[[], np.ndarray] | Any, *,
                 runtime_dir=None, flags=None, focus_loop_interval_ms=None,
                 input_width=None, input_height=None, click_hold_ms=25,
                 detach_on_inactive=False, features=3, dll_path=None,
                 config: MaaProtoConfig | None = None):
        self.session: MaaProtoSession | None = None
        self._hwnd = hwnd
        self._capture = screencap
        self._options = dict(runtime_dir=runtime_dir, config=config, flags=flags,
                             focus_loop_interval_ms=focus_loop_interval_ms,
                             input_width=input_width, input_height=input_height,
                             dll_path=dll_path)
        self._hold_ms = click_hold_ms
        self._detach_on_inactive = detach_on_inactive
        self._features = features
        self.last_error = ""
        super().__init__()

    def connect(self) -> bool:
        if self.connected():
            return True
        self.close()
        try:
            self.session = MaaProtoSession.attach(self._hwnd, **self._options)
        except (OSError, RuntimeError, ValueError) as exc:
            self.last_error = str(exc)
            return False
        self.last_error = ""
        return True

    def connected(self) -> bool:
        return self.session is not None and self.session.is_connected()

    def request_uuid(self) -> str:
        return f"MaaProtoInput:0x{self._hwnd:X}"

    def get_features(self) -> int:
        return self._features

    def start_app(self, intent: str) -> bool:
        return not intent

    def stop_app(self, intent: str) -> bool:
        return not intent

    def screencap(self) -> np.ndarray | None:
        if callable(self._capture):
            return self._capture()
        if self._capture is None:
            return None
        job = self._capture.post_screencap().wait()
        if not getattr(job, "succeeded", True):
            return None
        return self._capture.cached_image

    def click(self, x, y):
        return self.session is not None and self.session.click(x, y, hold_ms=self._hold_ms)

    def swipe(self, x1, y1, x2, y2, duration):
        return self.session is not None and self.session.swipe(x1, y1, x2, y2, duration)

    def touch_down(self, contact, x, y, pressure):
        return self.session is not None and self.session.touch_down(contact, x, y, pressure)

    def touch_move(self, contact, x, y, pressure):
        return self.session is not None and self.session.touch_move(contact, x, y, pressure)

    def touch_up(self, contact):
        return self.session is not None and self.session.touch_up(contact)

    def click_key(self, keycode):
        return self.session is not None and self.session.click_key(keycode, self._hold_ms)

    def key_down(self, keycode):
        return self.session is not None and self.session.key_down(keycode)

    def key_up(self, keycode):
        return self.session is not None and self.session.key_up(keycode)

    def input_text(self, text):
        return self.session is not None and self.session.input_text(text)

    def scroll(self, dx, dy):
        return self.session is not None and self.session.scroll(dx, dy)

    def relative_move(self, dx, dy):
        return self.session is not None and self.session.relative_move(dx, dy)

    def shell(self, cmd, timeout):
        return None

    def inactive(self) -> bool:
        return not self._detach_on_inactive or self.close()

    def get_custom_info(self) -> dict[str, Any]:
        if self.session is None:
            return {}
        try:
            s = self.session.get_status()
        except RuntimeError as exc:
            self.last_error = str(exc)
            return {}
        return {
            "backend": "MaaProtoInput", "hwnd": f"0x{s.target_hwnd:X}", "pid": s.target_pid,
            "client_width": s.client_width, "client_height": s.client_height,
            "physical_width": s.physical_width, "physical_height": s.physical_height,
            "virtual_mouse_x": s.virtual_mouse_x, "virtual_mouse_y": s.virtual_mouse_y,
            "events": s.synthesized_events_count,
        }

    def close(self) -> bool:
        session, self.session = self.session, None
        return session is None or session.close()

    def __del__(self):
        try:
            self.close()
        finally:
            destroy = getattr(super(), "__del__", None)
            if destroy is not None:
                destroy()
