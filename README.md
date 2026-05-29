## ⚠️ Disclaimer

For educational use only. Using in competitive games may violate ToS. Use at your own risk.

# R6 Recoil Control Tool

Auto-aim assist that detects your weapon and compensates for recoil in Rainbow Six Siege.

## Quick Start

**Option 1: Pre-built Executable** (easiest)

- Download the latest release with `cheat.exe` and `configs.ini`
- Run the `.exe` directly, no Python needed

**Option 2: From Source**

```bash
# Setup
python -m venv env
.\env\Scripts\activate
pip install numpy mss pillow pynput PyQt6 keyboard PyInstaller

# Run
python cheat.py

# Build executable
make
```

## What It Does

- Detects which weapon you're holding
- Automatically adjusts your mouse to counter recoil
- Per-weapon customization in `configs.ini`

## Supported Weapons

F2, R4C, SCORPION, SMG 12, SMG 11, GRIM, AK-12, T-5 SMG, MP7, KAPKAN, and more.

## Customize Recoil

Edit `configs.ini`:

```ini
[WEAPON_NAME]
vertical = 30        # pixels down
horizontal = -2      # pixels left/right
delay = 9            # milliseconds
```

## ⚠️ Disclaimer

For educational use only. Using in competitive games may violate ToS. Use at your own risk.
