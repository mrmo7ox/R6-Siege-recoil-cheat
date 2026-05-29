SRC = cheat.py

all:
	python -m PyInstaller --onefile --console --name cheat \
		--add-data "guns;guns" \
		--hidden-import numpy \
		--hidden-import mss \
		--hidden-import PIL \
		--hidden-import pynput \
		--hidden-import configparser \
		--hidden-import ctypes \
		$(SRC)