CXX      = x86_64-w64-mingw32-g++
CXXFLAGS = -std=c++17 -Wall -O2 -I./imgui -I./imgui/backends
LDFLAGS  = -mwindows -static -static-libgcc -static-libstdc++ -lgdiplus -lgdi32 -lole32 -lopengl32 -lcomctl32 -lshlwapi -ldwmapi

MAIN_SRC    = main.cpp
IMGUI_SRC   = imgui/imgui.cpp imgui/imgui_draw.cpp imgui/imgui_widgets.cpp imgui/imgui_tables.cpp
BACKEND_SRC = imgui/backends/imgui_impl_win32.cpp imgui/backends/imgui_impl_opengl3.cpp
SOURCES     = $(MAIN_SRC) $(IMGUI_SRC) $(BACKEND_SRC)

TARGET = main.exe

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)

clean:
	del /f $(TARGET) 2>nul || rm -f $(TARGET)

.PHONY: all clean