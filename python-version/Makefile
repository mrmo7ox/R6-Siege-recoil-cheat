SRC = cheat.py

all:
	c++ main.cpp

py:
	python -m PyInstaller --onefile --console --name cheat \
		--add-data "guns;guns" \
		--hidden-import numpy \
		--hidden-import mss \
		--hidden-import PIL \
		--hidden-import pynput \
		--hidden-import configparser \
		--hidden-import ctypes \
		$(SRC)