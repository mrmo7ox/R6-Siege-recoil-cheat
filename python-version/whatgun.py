import os
import configparser
import numpy as np
import mss
from PIL import Image
import keyboard
import sys


def resource_path(relative_path):
    try:
        base_path = sys._MEIPASS
    except Exception:
        base_path = os.path.abspath(".")
    return os.path.join(base_path, relative_path)

config = configparser.ConfigParser()
config.read(resource_path("guns/config.txt"))
weapons_data = {}

print("--- INITIALIZING WEAPON DATA ---")
for section in config.sections():
    try:

        def clean_val(val):
            return int(val.replace("px", "").strip())
        width = clean_val(config[section]["Width"])
        height = clean_val(config[section]["Height"])
        x = clean_val(config[section]["X"])
        y = clean_val(config[section]["Y"])
        img_path = resource_path(f"guns/{section}.png")
        if not os.path.exists(img_path):
            print(f"[!] Warning: Missing image for {section}: {img_path}")
            continue
        ref_pil = Image.open(img_path).convert("RGBA")
        ref_array = np.array(ref_pil)
        ref_bgra = ref_array.copy()
        ref_bgra[:, :, [0, 2]] = ref_bgra[:, :, [2, 0]]
        ref_bgra = ref_bgra.astype(np.int16)
        weapons_data[section] = {
            "image": ref_bgra,
            "monitor": {
                "top": y,
                "left": x,
                "width": width,
                "height": height,
            },
        }
        print(f"[+] {section} (Shape: {ref_bgra.shape}) rah tlouda")
    except Exception as e:
        print(f"[!] Error matloudach {section}: {e}")

print(f"\n tswar has  {len(weapons_data)} guns.")


os.makedirs("tmp_debug", exist_ok=True)
sct = mss.MSS()

def scan_for_weapon():
    detected_this_frame = None
    for gun_name, data in weapons_data.items():
        monitor = data["monitor"]
        ref_img = data["image"]
        screenshot = sct.grab(monitor)
        current_screen = np.array(screenshot, dtype=np.int16)
        debug_img = Image.frombytes(
            "RGB", screenshot.size, screenshot.bgra, "raw", "BGRX"
        )
        debug_img.save(f"tmp_debug/seen_{gun_name}.png")
        if current_screen.shape != ref_img.shape:
            print(
                f"[!] {gun_name}: SHAPE MISMATCH! Image is {ref_img.shape}, but Config grabbed {current_screen.shape}"
            )
            continue
        difference = np.abs(current_screen - ref_img)
        mean_diff = np.mean(difference)
        print(f"[*] {gun_name} Score: {mean_diff:.2f} (Needs to be < 5.0)")
        if mean_diff < 5.0:
            detected_this_frame = gun_name

    if detected_this_frame is None:
        print(
            "\n[-] None detected. Go check the 'tmp_debug' folder to see what it captured!"
        )
    else:
        print(f"\n[>] EQUIPPED: {detected_this_frame}")


keyboard.add_hotkey("f2", scan_for_weapon)
keyboard.wait("esc")
