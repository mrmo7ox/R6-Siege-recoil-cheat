import os
import configparser
import threading
import ctypes
from pathlib import Path
import numpy as np
import mss
from PIL import Image
import customtkinter as ctk
import pynput.mouse
import pynput.keyboard
import sys

vertical_force = 5
horizontal_force = 0
delay_ms = 9
recoil_enabled = True
debug_mode = False
CONFIG_FILE = "configs.ini"
WEAPON_CONFIG = "guns/config.txt"
WEAPON_IMAGE_DIR = "guns"

recoil_active = False
recoil_stop_event = threading.Event()
pressed_buttons = set()
buttons_lock = threading.Lock()


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [
        ("dx", ctypes.c_long),
        ("dy", ctypes.c_long),
        ("mouseData", ctypes.c_ulong),
        ("dwFlags", ctypes.c_ulong),
        ("time", ctypes.c_ulong),
        ("dwExtraInfo", ctypes.POINTER(ctypes.c_ulong)),
    ]

class INPUT(ctypes.Structure):
    class _I(ctypes.Union):
        _fields_ = [("mi", MOUSEINPUT)]

    _anonymous_ = ("_i",)
    _fields_ = [("type", ctypes.c_ulong), ("_i", _I)]

def send_mouse_move(dx: int, dy: int):
    inp = INPUT()
    inp.type = 0
    inp.mi.dx = dx
    inp.mi.dy = dy
    inp.mi.mouseData = 0
    inp.mi.dwFlags = 0x0001
    inp.mi.time = 0
    inp.mi.dwExtraInfo = None
    ctypes.windll.user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT))

def recoil_loop():
    global recoil_active
    while not recoil_stop_event.is_set():
        with buttons_lock:
            if recoil_enabled and {"left", "right"}.issubset(pressed_buttons):
                send_mouse_move(horizontal_force, vertical_force)
            else:
                break
        recoil_stop_event.wait(delay_ms / 1000.0)
    recoil_active = False

def on_mouse_click(x, y, button, pressed):
    global recoil_active
    btn = (
        "left"
        if button == pynput.mouse.Button.left
        else "right" if button == pynput.mouse.Button.right else None
    )
    if btn is None:
        return
    with buttons_lock:
        if pressed:
            pressed_buttons.add(btn)
        else:
            pressed_buttons.discard(btn)

    if not recoil_active and {"left", "right"}.issubset(pressed_buttons):
        recoil_active = True
        recoil_stop_event.clear()
        threading.Thread(target=recoil_loop, daemon=True).start()
    if not pressed and recoil_active:
        recoil_stop_event.set()

def _read_config_file(filepath: str) -> configparser.ConfigParser:
    config = configparser.ConfigParser()
    path = Path(filepath)
    if not path.exists():
        return config
    raw = path.read_bytes()
    if raw.startswith(b"\xff\xfe"):
        text = raw[2:].decode("utf-16-le")
    elif raw.startswith(b"\xfe\xff"):
        text = raw[2:].decode("utf-16-be")
    elif raw.startswith(b"\xef\xbb\xbf"):
        text = raw[3:].decode("utf-8")
    else:
        text = raw.decode("utf-8")
    config.read_string(text)
    return config

def _write_config_file(filepath: str, config: configparser.ConfigParser):
    with open(filepath, "w", encoding="utf-8") as f:
        config.write(f)


def load_config_list():
    config = _read_config_file(CONFIG_FILE)
    return config.sections()


def resource_path(relative_path):
    try:
        base_path = sys._MEIPASS
    except Exception:
        base_path = os.path.abspath(".")
    return os.path.join(base_path, relative_path)


class WeaponDetector:
    def __init__(self):
        self.weapons_data = {}
        self.load_weapon_configs()
    def load_weapon_configs(self):
        config = configparser.ConfigParser()
        config.read(resource_path(WEAPON_CONFIG))
        for section in config.sections():
            try:

                def clean_val(val):
                    return int(val.replace("px", "").strip())
                width = clean_val(config[section]["Width"])
                height = clean_val(config[section]["Height"])
                x = clean_val(config[section]["X"])
                y = clean_val(config[section]["Y"])
                img_path = resource_path(
                    os.path.join(WEAPON_IMAGE_DIR, f"{section}.png")
                )
                if not os.path.exists(img_path):
                    print(f"[!] Missing image for {section}: {img_path}")
                    continue

                ref_pil = Image.open(img_path).convert("RGBA")
                ref_array = np.array(ref_pil)
                ref_bgra = ref_array.copy()
                ref_bgra[:, :, [0, 2]] = ref_bgra[:, :, [2, 0]]  # RGBA -> BGRA
                ref_bgra = ref_bgra.astype(np.int16)
                self.weapons_data[section] = {
                    "image": ref_bgra,
                    "monitor": {
                        "top": y,
                        "left": x,
                        "width": width,
                        "height": height,
                    },
                }
            except Exception as e:
                print(f"[!] Error loading {section}: {e}")
    def scan(self, debug_folder="tmp_debug"):
        if not self.weapons_data:
            return None

        if debug_mode:
            os.makedirs(debug_folder, exist_ok=True)
        sct = mss.MSS()
        detected = None
        for gun_name, data in self.weapons_data.items():
            monitor = data["monitor"]
            ref_img = data["image"]
            screenshot = sct.grab(monitor)
            current_screen = np.array(screenshot, dtype=np.int16)
            if debug_mode:
                debug_img = Image.frombytes(
                    "RGB", screenshot.size, screenshot.bgra, "raw", "BGRX"
                )
                debug_img.save(os.path.join(debug_folder, f"seen_{gun_name}.png"))
            if current_screen.shape != ref_img.shape:
                print(f"[!] {gun_name}: shape mismatch")
                continue
            difference = np.abs(current_screen - ref_img)
            mean_diff = np.mean(difference)
            if mean_diff < 5.0:
                detected = gun_name
                break
        return detected

class CombinedApp(ctk.CTk):
    def __init__(self):
        super().__init__()
        self.title("Universal Recoil + Weapon Detector")
        self.geometry("420x680")
        self.resizable(False, False)
        ctk.set_appearance_mode("System")
        ctk.set_default_color_theme("blue")
        self.main_frame = ctk.CTkFrame(self, corner_radius=10)
        self.main_frame.pack(fill="both", expand=True, padx=10, pady=10)
        self._build_recoil_section()
        self._build_detection_section()
        self._build_switches()
        listener = pynput.mouse.Listener(on_click=on_mouse_click)
        listener.daemon = True
        listener.start()
        kb_listener = pynput.keyboard.GlobalHotKeys({"<f2>": self._on_scan_hotkey})
        kb_listener.daemon = True
        kb_listener.start()
    def _build_recoil_section(self):
        frame = ctk.CTkFrame(self.main_frame, corner_radius=8)
        frame.pack(fill="x", pady=5)
        ctk.CTkLabel(frame, text="RECOIL CONTROL", font=("Segoe UI", 14, "bold")).pack(
            pady=5
        )
        ctk.CTkLabel(frame, text="Vertical Force").pack(anchor="w", padx=10)
        self.v_slider = ctk.CTkSlider(
            frame, from_=1, to=40, command=self._on_slider_change
        )
        self.v_slider.set(vertical_force)
        self.v_slider.pack(fill="x", padx=10)
        self.v_label = ctk.CTkLabel(frame, text=str(vertical_force))
        self.v_label.pack(anchor="e", padx=20)
        ctk.CTkLabel(frame, text="Horizontal Force").pack(anchor="w", padx=10)
        self.h_slider = ctk.CTkSlider(
            frame, from_=-10, to=10, number_of_steps=20, command=self._on_slider_change
        )
        self.h_slider.set(horizontal_force)
        self.h_slider.pack(fill="x", padx=10)
        self.h_label = ctk.CTkLabel(frame, text=str(horizontal_force))
        self.h_label.pack(anchor="e", padx=20)
        ctk.CTkLabel(frame, text="Delay (ms)").pack(anchor="w", padx=10)
        self.d_slider = ctk.CTkSlider(
            frame, from_=1, to=30, command=self._on_slider_change
        )
        self.d_slider.set(delay_ms)
        self.d_slider.pack(fill="x", padx=10)
        self.d_label = ctk.CTkLabel(frame, text=str(delay_ms))
        self.d_label.pack(anchor="e", padx=20)
        ctk.CTkLabel(frame, text="Config Name").pack(anchor="w", padx=10)
        self.name_entry = ctk.CTkEntry(frame, placeholder_text="Name...")
        self.name_entry.pack(fill="x", padx=10, pady=2)
        btn_frame = ctk.CTkFrame(frame, fg_color="transparent")
        btn_frame.pack(fill="x", padx=10, pady=5)
        ctk.CTkButton(
            btn_frame,
            text="Save",
            command=self.save_config,
            fg_color="#2e7d32",
            hover_color="#1b5e20",
            width=60,
        ).pack(side="left", padx=2)
        self.config_menu = ctk.CTkOptionMenu(
            btn_frame, values=load_config_list(), command=self._on_config_selected
        )
        self.config_menu.pack(side="left", fill="x", expand=True, padx=2)
        ctk.CTkButton(
            btn_frame,
            text="Load",
            command=self.load_config,
            fg_color="#1565c0",
            hover_color="#0d47a1",
            width=60,
        ).pack(side="left", padx=2)
        ctk.CTkButton(
            btn_frame,
            text="Del",
            command=self.delete_config,
            fg_color="#c62828",
            hover_color="#b71c1c",
            width=40,
        ).pack(side="left", padx=2)

        self._refresh_config_list()

    def _on_slider_change(self, value=None):
        global vertical_force, horizontal_force, delay_ms
        vertical_force = int(self.v_slider.get())
        horizontal_force = int(self.h_slider.get())
        delay_ms = int(self.d_slider.get())
        self.v_label.configure(text=str(vertical_force))
        self.h_label.configure(text=str(horizontal_force))
        self.d_label.configure(text=str(delay_ms))

    def save_config(self):
        name = self.name_entry.get().strip()
        if not name:
            self._flash("Enter a name!", "#ff5252")
            return
        config = _read_config_file(CONFIG_FILE)
        if not config.has_section(name):
            config.add_section(name)
        config.set(name, "vertical", str(vertical_force))
        config.set(name, "horizontal", str(horizontal_force))
        config.set(name, "delay", str(delay_ms))
        _write_config_file(CONFIG_FILE, config)
        self._refresh_config_list()
        self._flash(f"Saved '{name}'", "#4caf50")

    def load_config(self):
        name = self.config_menu.get()
        if not name:
            return
        config = _read_config_file(CONFIG_FILE)
        try:
            v = config.getint(name, "vertical")
            h = config.getint(name, "horizontal")
            d = config.getint(name, "delay")
        except:
            self._flash("Invalid config!", "#ff5252")
            return
        self.v_slider.set(v)
        self.h_slider.set(h)
        self.d_slider.set(d)
        self._on_slider_change()
        self.name_entry.delete(0, "end")
        self.name_entry.insert(0, name)
        self._flash(f"Loaded '{name}'", "#4caf50")

    def delete_config(self):
        name = self.config_menu.get()
        if not name:
            return
        config = _read_config_file(CONFIG_FILE)
        if config.has_section(name):
            config.remove_section(name)
            _write_config_file(CONFIG_FILE, config)
        self._refresh_config_list()
        self._flash(f"Deleted '{name}'", "#4caf50")

    def _refresh_config_list(self):
        configs = load_config_list()
        self.config_menu.configure(values=configs)
        if configs:
            self.config_menu.set(configs[0])
        else:
            self.config_menu.set("")

    def _on_config_selected(self, choice):
        self.name_entry.delete(0, "end")
        self.name_entry.insert(0, choice)

    def _build_detection_section(self):
        frame = ctk.CTkFrame(self.main_frame, corner_radius=8)
        frame.pack(fill="x", pady=5)

        ctk.CTkLabel(
            frame, text="WEAPON DETECTION", font=("Segoe UI", 14, "bold")
        ).pack(pady=5)

        btn_frame = ctk.CTkFrame(frame, fg_color="transparent")
        btn_frame.pack(fill="x", padx=10, pady=5)
        self.scan_btn = ctk.CTkButton(
            btn_frame, text="Scan Now (F2)", command=self.scan_weapon
        )
        self.scan_btn.pack(side="left", padx=2)
        self.auto_load_btn = ctk.CTkButton(
            btn_frame, text="Auto-Load If Match", command=self.auto_load_detected
        )
        self.auto_load_btn.pack(side="left", padx=2)

        self.detect_label = ctk.CTkLabel(
            frame,
            text="No weapon detected",
            fg_color="gray30",
            corner_radius=5,
            font=("Segoe UI", 11),
        )
        self.detect_label.pack(fill="x", padx=10, pady=5)
        self.last_detected = None

    def scan_weapon(self):
        """Run weapon detection in a thread to avoid GUI freeze."""
        self.scan_btn.configure(state="disabled", text="Scanning...")
        threading.Thread(target=self._do_scan, daemon=True).start()

    def _do_scan(self):
        detector = WeaponDetector()
        result = detector.scan()
        self.last_detected = result
        if result:
            text = f"Detected: {result}"
            fg = "#4caf50"
            self.after(0, self.auto_load_detected)
        else:
            text = "None detected"
            fg = "#ff5252"
        self.after(0, lambda: self.detect_label.configure(text=text, fg_color=fg))
        self.after(
            0, lambda: self.scan_btn.configure(state="normal", text="Scan Now (F2)")
        )

    def auto_load_detected(self):
        if not self.last_detected:
            self._flash("No weapon detected yet!", "#ff5252")
            return
        name = self.last_detected.strip()
        config = _read_config_file(CONFIG_FILE)
        if config.has_section(name):
            try:
                v = config.getint(name, "vertical")
                h = config.getint(name, "horizontal")
                d = config.getint(name, "delay")
                self.v_slider.set(v)
                self.h_slider.set(h)
                self.d_slider.set(d)
                self._on_slider_change()
                self.name_entry.delete(0, "end")
                self.name_entry.insert(0, name)
                if name in self.config_menu.cget("values"):
                    self.config_menu.set(name)
                self._flash(f"Loaded config for {name}", "#4caf50")
            except:
                self._flash("Config exists but invalid!", "#ff5252")
        else:
            self._flash(f"No saved config for '{name}'", "#ff5252")

    def _on_scan_hotkey(self):
        self.after(0, self.scan_weapon)

    def _build_switches(self):
        switch_frame = ctk.CTkFrame(self.main_frame, corner_radius=8)
        switch_frame.pack(fill="x", pady=5)

        self.recoil_switch = ctk.CTkSwitch(
            switch_frame, text="Recoil ON/OFF", command=self._toggle_recoil
        )
        self.recoil_switch.select()
        self.recoil_switch.pack(side="left", padx=10, pady=10)

        self.debug_switch = ctk.CTkSwitch(
            switch_frame, text="Debug Screenshots", command=self._toggle_debug
        )
        self.debug_switch.pack(side="left", padx=10, pady=10)

    def _toggle_recoil(self):
        global recoil_enabled
        recoil_enabled = self.recoil_switch.get()
        if not recoil_enabled and recoil_active:
            recoil_stop_event.set()

    def _toggle_debug(self):
        global debug_mode
        debug_mode = self.debug_switch.get()

    def _flash(self, msg, color):
        if hasattr(self, "_status_label"):
            self._status_label.destroy()
        self._status_label = ctk.CTkLabel(
            self.main_frame,
            text=msg,
            fg_color=color,
            corner_radius=6,
            text_color="white",
            font=("Segoe UI", 10, "bold"),
        )
        self._status_label.pack(pady=5)
        self.after(2000, self._status_label.destroy)


if __name__ == "__main__":
    app = CombinedApp()
    app.mainloop()
