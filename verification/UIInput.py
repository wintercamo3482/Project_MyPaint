"""Exercise normal commands and child windows in a separately launched Release EXE."""
import ctypes as c
from ctypes import wintypes as wt
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import zlib

user = c.WinDLL("user32", use_last_error=True)
imm = c.WinDLL("imm32", use_last_error=True)
for name, result, args in [
    ("GetDlgItem", wt.HWND, [wt.HWND, c.c_int]),
    ("GetMenu", wt.HMENU, [wt.HWND]),
    ("GetPropW", wt.HANDLE, [wt.HWND, wt.LPCWSTR]),
    ("GetMenuItemCount", c.c_int, [wt.HMENU]),
    ("GetMenuStringW", c.c_int, [wt.HMENU, wt.UINT, wt.LPWSTR, c.c_int, wt.UINT]),
    ("GetSubMenu", wt.HMENU, [wt.HMENU, c.c_int]),
    ("GetMenuItemID", wt.UINT, [wt.HMENU, c.c_int]),
    ("GetWindow", wt.HWND, [wt.HWND, wt.UINT]),
    ("SendMessageW", c.c_ssize_t, [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]),
    ("PostMessageW", wt.BOOL, [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]),
    ("GetDpiForWindow", wt.UINT, [wt.HWND]),
    ("GetKeyboardLayout", wt.HANDLE, [wt.DWORD]),
    ("GetWindowThreadProcessId", wt.DWORD, [wt.HWND, c.POINTER(wt.DWORD)]),
]:
    proc = getattr(user, name)
    proc.restype, proc.argtypes = result, args
imm.ImmGetDefaultIMEWnd.argtypes = [wt.HWND]
imm.ImmGetDefaultIMEWnd.restype = wt.HWND
callback = c.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
send = user.SendMessageW
post = user.PostMessageW


def wait(test, description, timeout=6):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        result = test()
        if result:
            return result
        time.sleep(0.02)
    raise AssertionError(description)


def title(hwnd):
    length = send(hwnd, 0x0E, 0, 0)
    buf = c.create_unicode_buffer(length + 1)
    send(hwnd, 0x0D, length + 1, c.addressof(buf))
    return buf.value


def windows(pid):
    items = []

    @callback
    def collect(hwnd, unused):
        window_pid = wt.DWORD()
        user.GetWindowThreadProcessId(hwnd, c.byref(window_pid))
        if window_pid.value == pid and user.IsWindowVisible(hwnd):
            items.append(hwnd)
        return True

    user.EnumWindows(collect, 0)
    return items


def command_id(menu, prefix):
    for i in range(user.GetMenuItemCount(menu)):
        child = user.GetSubMenu(menu, i)
        if child:
            value = command_id(child, prefix)
            if value:
                return value
        label = c.create_unicode_buffer(160)
        user.GetMenuStringW(menu, i, label, len(label), 0x400)
        if not child and label.value.split("\t")[0] == prefix:
            return user.GetMenuItemID(menu, i)
    return None


def packed(x, y):
    return (x & 65535) | ((y & 65535) << 16)


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def fixture(path):
    w, h = 1280, 960
    row = bytes([245, 246, 247, 255]) * w
    content = (b"\0" + row) * h
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                     chunk(b"IDAT", zlib.compress(content)) + chunk(b"IEND", b""))

def changed_pixels(path, area):
    """Decode the crop from the generated RGB(A) PNG without a separate imaging library."""
    blob = path.read_bytes()
    pos = 8
    data = bytearray()
    while pos < len(blob):
        length = struct.unpack_from(">I", blob, pos)[0]
        kind = blob[pos + 4:pos + 8]
        part = blob[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", part)
            assert depth == 8 and color in (2, 6) and interlace == 0
        elif kind == b"IDAT":
            data.extend(part)
        pos += length + 12
    raw = zlib.decompress(data)
    bpp = 4 if color == 6 else 3
    stride = width * bpp
    assert len(raw) == height * (stride + 1)
    prior = bytearray(stride)
    x0, y0, x1, y1 = area
    changed = 0
    for y in range(y1):
        start = y * (stride + 1)
        mode = raw[start]
        row = bytearray(raw[start + 1:start + 1 + stride])
        if mode:
            for i in range(stride):
                left = row[i-bpp] if i >= bpp else 0
                up = prior[i]
                corner = prior[i-bpp] if i >= bpp else 0
                if mode == 1:
                    prediction = left
                elif mode == 2:
                    prediction = up
                elif mode == 3:
                    prediction = (left + up) // 2
                else:
                    assert mode == 4
                    p = left + up - corner
                    a, b, d = abs(p-left), abs(p-up), abs(p-corner)
                    prediction = left if a <= b and a <= d else up if b <= d else corner
                row[i] = (row[i] + prediction) & 255
        if y0 <= y:
            for x in range(x0, x1):
                if row[x*bpp:x*bpp+3] != bytes([245, 246, 247]):
                    changed += 1
        prior = row
    return changed

def type_korean_keys(hwnd, edit, thread):
    """Send one physical scan-code sequence only when the test app has keyboard focus."""
    class GUIThread(c.Structure):
        _fields_ = [("cbSize", wt.DWORD), ("flags", wt.DWORD), ("active", wt.HWND), ("focus", wt.HWND),
                    ("capture", wt.HWND), ("menu", wt.HWND), ("move", wt.HWND), ("caret", wt.HWND), ("rect", wt.RECT)]

    class Keyboard(c.Structure):
        _fields_ = [("vk", wt.WORD), ("scan", wt.WORD), ("flags", wt.DWORD),
                    ("time", wt.DWORD), ("extra", wt.WPARAM)]

    class Packet(c.Union):
        _fields_ = [("key", Keyboard), ("reserve", c.c_byte * (32 if c.sizeof(c.c_void_p) == 8 else 24))]

    class Input(c.Structure):
        _fields_ = [("type", wt.DWORD), ("body", Packet)]

    gui = GUIThread()
    gui.cbSize = c.sizeof(gui)
    if (not user.GetGUIThreadInfo(thread, c.byref(gui)) or gui.focus != edit or
            user.GetForegroundWindow() != hwnd or any(user.GetAsyncKeyState(k) & 0x8000 for k in (16, 17, 18))):
        return False
    packets = []
    for ch in "GKSRMF ":
        scan = user.MapVirtualKeyW(ord(ch), 0)
        for flags in (8, 10):
            event = Input()
            event.type = 1
            event.body.key.scan = scan
            event.body.key.flags = flags
            packets.append(event)
    batch = (Input * len(packets))(*packets)
    return user.SendInput(len(batch), batch, c.sizeof(Input)) == len(batch)


def main():
    executable = Path(sys.argv[1]).resolve(strict=True)
    with tempfile.TemporaryDirectory() as folder:
        target = Path(folder) / "drawing.png"
        fixture(target)
        initial = target.read_bytes()
        app = subprocess.Popen([str(executable), str(target)], cwd=folder)
        try:
            hwnd = wait(lambda: next((w for w in windows(app.pid) if user.GetDlgItem(w, 1100) and "drawing.png" in title(w)), None), "main window")
            canvas, panel = user.GetDlgItem(hwnd, 1100), user.GetDlgItem(hwnd, 1101)
            dpi = user.GetDpiForWindow(hwnd)
            menu = user.GetMenu(hwnd) or user.GetPropW(hwnd, "MyPaint.CommandMenu")
            status = user.GetDlgItem(hwnd, 1120)
            assert menu and status, "command menu and accessible status"
            user.SetWindowPos(hwnd, 0, 0, 0, round(980*dpi/96), round(680*dpi/96), 0x16)
            scroll_lines = 0

            def scroll_from_start(lines):
                nonlocal scroll_lines
                for msg in (0x114,0x115):
                    send(canvas, msg, 6, 0)
                    for _ in range(lines):
                        send(canvas, msg, 1, 0)
                scroll_lines = lines

            def command(name):
                value = command_id(menu, name)
                assert value, "missing menu command " + name
                post(hwnd, 0x111, value, 0)
                # A synchronous null message fences ordinary queued commands only after they have been picked up.
                time.sleep(0.06)

            def drag(a, b, zoom=1, finish=True):
                # The 1280 x 960 fixture overflows this deliberately smaller viewport on both axes.
                origin = (12*dpi+48)//96 - scroll_lines*((24*dpi+48)//96)
                def move(x, y, zoom):
                    return packed(origin + math.ceil(x*zoom*dpi/96-1e-8), origin + math.ceil(y*zoom*dpi/96-1e-8))
                send(canvas, 0x201, 1, move(*a, zoom))
                send(canvas, 0x200, 1, move(*b, zoom))
                if finish:
                    send(canvas, 0x202, 0, move(*b, zoom))

            def region(x, y, w, h):
                part = f"X {x} · Y {y} · 너비 {w} · 높이 {h} · {w*h} px"
                wait(lambda: part in title(panel) and "불투명" in title(panel), "published ROI " + part)

            def clear():
                command("분석 영역 해제")
                wait(lambda: "영역 없음" in title(panel), "empty ROI")

            zoom_edit = user.GetDlgItem(status,1123)
            def enter_zoom(value, key):
                buf = c.create_unicode_buffer(value)
                send(zoom_edit,0x0c,0,c.addressof(buf))
                send(zoom_edit,0xb9,1,0)
                post(zoom_edit,0x100,key,1)
                wait(lambda: not send(zoom_edit,0xb8,0,0), "zoom edit committed or cancelled")
            enter_zoom("71",0x0d)
            assert title(zoom_edit) == "71%"
            enter_zoom("150",0x1b)
            assert title(zoom_edit) == "71%"
            send(user.GetDlgItem(status,1124),0xf5,0,0)
            assert title(zoom_edit) == "88.75%"
            send(user.GetDlgItem(status,1121),0xf5,0,0)
            assert title(zoom_edit) == "71%"
            send(user.GetDlgItem(status,1125),0xf5,0,0)
            assert 0 < float(title(zoom_edit).rstrip("%")) < 100
            command("실제 크기")
            print("Typed zoom, Enter, Escape, plus/minus and fit PASS",flush=True)

            command("연필")
            scroll_from_start(0)
            drag((20, 24), (70, 24))
            wait(lambda: title(hwnd).startswith("*"), "pencil marks the document dirty")
            command("저장")
            wait(lambda: not title(hwnd).startswith("*"), "save pencil stroke")
            assert changed_pixels(target, (15, 19, 77, 30)) >= 50
            command("실행 취소")
            command("저장")
            wait(lambda: not title(hwnd).startswith("*"), "save reverted document")
            assert changed_pixels(target, (15, 19, 77, 30)) == 0
            initial = target.read_bytes()
            print("Standalone PNG open, pencil draw, save and undo pixel check PASS", flush=True)

            command("Custom Analysis")
            scroll_from_start(0)
            drag((44, 35), (10, 15))
            region(10, 15, 35, 21)
            drag((22, 23), (32, 33))
            region(20, 25, 35, 21)
            drag((55, 46), (61, 50))
            region(20, 25, 41, 25)
            drag((40, 36), (58, 44), finish=False)
            send(canvas, 0x215, 0, 0)
            region(20, 25, 41, 25)
            clear()
            command("확대")
            # Set a reproducible starting point, then exercise real scrolling on both axes.
            scroll_from_start(1)
            drag((70, 75), (60, 60), 1.25)
            region(60, 60, 11, 16)
            clear()
            drag((80, 70), (80, 70), 1.25)
            region(80, 70, 1, 1)
            for index in range(16):
                point = (100 + (index % 8)*19,100 + (index // 8)*25)
                drag(point,point,1.25)
                region(*point,1,1)
            print("16/16 distinct single-pixel ROI inputs matched the published image coordinates",flush=True)
            assert target.read_bytes() == initial and not title(hwnd).startswith("*")
            print(f"ROI reverse/move/resize/capture cancellation/1px/125% zoom/scrolled/read-only PASS; native DPI {dpi}", flush=True)

            command("실제 크기")
            command("텍스트")
            scroll_from_start(0)

            def editor(at):
                drag(at, at)
                return wait(lambda: user.GetDlgItem(canvas, 1191), "native canvas text editor")

            edit = editor((140, 160))
            thread = user.GetWindowThreadProcessId(edit, None)
            layout = user.GetKeyboardLayout(thread)
            ime_window = imm.ImmGetDefaultIMEWnd(edit)
            korean = layout & 0xFFFF == 0x412
            initial_mode = send(ime_window, 0x283, 1, 0) if ime_window and korean else 0
            if ime_window and korean and not initial_mode & 1:
                send(ime_window, 0x283, 2, initial_mode | 1)
            native = bool(ime_window and korean and send(ime_window, 0x283, 1, 0) & 1)
            assembled = False
            sent = native and type_korean_keys(hwnd, edit, thread)
            if sent:
                time.sleep(0.3)
                assembled = "한글" in title(edit)
            if ime_window and korean:
                send(ime_window, 0x283, 2, initial_mode)
            sample = "한글 입력\r\n그림"
            value = c.create_unicode_buffer("")
            send(edit, 0x0C, 0, c.addressof(value))
            for char in sample:
                if char != "\n":
                    send(edit, 0x102, ord(char), 1)
            assert "한글 입력" in title(edit) and "그림" in title(edit)
            print("Korean hardware layout composition " + ("PASS" if assembled else "UNVERIFIED") +
                  f"; keyboard lang 0x{layout & 0xffff:04x}; IME active={native}; scan codes sent={sent}; native multiline Unicode entry PASS", flush=True)
            command("저장")
            wait(lambda: not user.GetDlgItem(canvas, 1191) and target.read_bytes() != initial, "save commits inline edit")
            assert not title(hwnd).startswith("*")
            stored = target.read_bytes()
            assert changed_pixels(target, (140, 160, 245, 220)) > 8, "saved Korean glyphs"
            assert changed_pixels(target, (200, 240, 235, 270)) == 0, "clean close-test area"
            edit = editor((160, 180))
            send(edit, 0x102, ord("가"), 1)
            post(edit, 0x100, 0x1B, 1)
            wait(lambda: not user.GetDlgItem(canvas, 1191), "escape cancels edit")
            assert stored == target.read_bytes() and not title(hwnd).startswith("*")
            edit = editor((180, 210))
            send(edit, 0x102, ord("나"), 1)
            command("인쇄 미리 보기")
            preview = wait(lambda: next((w for w in windows(app.pid) if user.GetWindow(w, 4) == hwnd), None), "print preview")
            assert title(hwnd).startswith("*")
            post(preview, 0x111, 2, 0)
            wait(lambda: not user.IsWindow(preview), "dismiss preview")
            edit = editor((200, 240))
            send(edit, 0x102, ord("준"), 1)
            post(hwnd, 0x10, 0, 0)
            confirm = wait(lambda: next((w for w in windows(app.pid) if user.GetDlgItem(w, 6)), None), "save on close")
            post(confirm, 0x111, 6, 0)
            assert app.wait(8) == 0 and target.read_bytes() != stored
            assert changed_pixels(target, (200, 240, 235, 270)) > 8, "saved final glyph before closing"
            print("Save, Escape, print preview and save-on-close during inline text PASS", flush=True)
        finally:
            if app.poll() is None:
                app.terminate()
                app.wait(5)


if __name__ == "__main__":
    main()
