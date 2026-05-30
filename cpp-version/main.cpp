#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commctrl.h>
#include <GL/gl.h>
#include <dwmapi.h>
#if defined(__MINGW32__) || defined(__MINGW64__)
typedef ULONG PROPID;
#endif
#include <gdiplus.h>
#include <shlwapi.h>
#include <atomic>
#include <vector>
#include <string>
#include <map>
#include <cmath>
#include <iostream>
#include <sstream>
#include <mutex>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_opengl3.h"

using namespace Gdiplus;

int vertical_force   = 5;
int horizontal_force = 0;
int delay_ms         = 9;
bool recoil_enabled  = true;
bool debug_mode      = false;
char config_name_buf[128] = "";

const wchar_t CONFIG_FILE[] = L"configs.ini";
const char WEAPON_CONFIG[]  = "guns/config.txt";
const char WEAPON_IMAGE_DIR[] = "guns";

HHOOK hKeyboardHook = NULL;

struct WeaponData {
    Gdiplus::Bitmap* ref_bmp = nullptr;
    RECT monitor;
};
std::map<std::string, WeaponData> weapons_data;
std::string last_detected;
std::vector<std::string> config_list_cache;
bool weapons_loaded = false;

bool g_drag_area = false;   
HWND g_hwnd = NULL;         
bool is_hidden = false;

DWORD WINAPI RecoilThreadProc(LPVOID) {
    while (true) {
        bool is_left  = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        bool is_right = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;

        if (recoil_enabled && is_left && is_right) {
            INPUT input = {0};
            input.type = INPUT_MOUSE;
            input.mi.dx = horizontal_force;
            input.mi.dy = vertical_force;
            input.mi.dwFlags = MOUSEEVENTF_MOVE;
            SendInput(1, &input, sizeof(INPUT));
            
            Sleep(delay_ms > 0 ? delay_ms : 1);
        } else {
            Sleep(1);
        }
    }
    return 0;
}


LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && wParam == WM_KEYDOWN) {
        KBDLLHOOKSTRUCT* pKey = (KBDLLHOOKSTRUCT*)lParam;
        if (pKey->vkCode == VK_F2) {
            if (g_hwnd) PostMessage(g_hwnd, WM_APP, 0, 0); 
        }
        if (pKey->vkCode == VK_F3) {
            if (g_hwnd) PostMessage(g_hwnd, WM_APP+2, 0, 0); 
        }
        if (pKey->vkCode == VK_F4) {
            if (g_hwnd) PostMessage(g_hwnd, WM_CLOSE, 0, 0); 
        }
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

std::wstring GetExeDirectory() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    PathRemoveFileSpecW(path);
    return path;
}

std::string WStringToUTF8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    std::string str(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &str[0], size, NULL, NULL);
    str.pop_back();
    return str;
}

std::wstring UTF8ToWString(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    std::wstring wstr(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &wstr[0], size);
    wstr.pop_back();
    return wstr;
}

std::vector<std::string> LoadConfigList() {
    std::vector<std::string> sections;
    wchar_t buffer[32768];
    std::wstring iniPath = GetExeDirectory() + L"\\" + CONFIG_FILE;
    GetPrivateProfileStringW(NULL, NULL, L"", buffer, 32768, iniPath.c_str());
    wchar_t* p = buffer;
    while (*p) {
        sections.push_back(WStringToUTF8(p));
        p += wcslen(p) + 1;
    }
    return sections;
}

void SaveConfig(const std::string& name, int v, int h, int d) {
    std::wstring iniPath = GetExeDirectory() + L"\\" + CONFIG_FILE;
    std::wstring wname = UTF8ToWString(name);
    WritePrivateProfileStringW(wname.c_str(), L"vertical",   std::to_wstring(v).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(wname.c_str(), L"horizontal", std::to_wstring(h).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(wname.c_str(), L"delay",      std::to_wstring(d).c_str(), iniPath.c_str());
}

bool LoadConfigValues(const std::string& name, int& v, int& h, int& d) {
    std::wstring iniPath = GetExeDirectory() + L"\\" + CONFIG_FILE;
    std::wstring wname = UTF8ToWString(name);
    v = GetPrivateProfileIntW(wname.c_str(), L"vertical",   -1, iniPath.c_str());
    h = GetPrivateProfileIntW(wname.c_str(), L"horizontal", -1, iniPath.c_str());
    d = GetPrivateProfileIntW(wname.c_str(), L"delay",      -1, iniPath.c_str());
    return (v != -1 && h != -1 && d != -1);
}

void DeleteConfig(const std::string& name) {
    std::wstring iniPath = GetExeDirectory() + L"\\" + CONFIG_FILE;
    std::wstring wname = UTF8ToWString(name);
    WritePrivateProfileStringW(wname.c_str(), NULL, NULL, iniPath.c_str());
}

bool LoadWeaponConfigs() {
    for (auto& pair : weapons_data) delete pair.second.ref_bmp;
    weapons_data.clear();

    std::string configPath = WStringToUTF8(GetExeDirectory()) + "\\" + WEAPON_CONFIG;
    std::wstring wConfigPath = UTF8ToWString(configPath);
    wchar_t buffer[32768];
    GetPrivateProfileStringW(NULL, NULL, L"", buffer, 32768, wConfigPath.c_str());
    if (buffer[0] == 0) return false;

    wchar_t* p = buffer;
    while (*p) {
        std::wstring wname(p);
        std::string name = WStringToUTF8(wname);
        p += wname.length() + 1;
        wchar_t val[64];
        GetPrivateProfileStringW(wname.c_str(), L"Width",  L"", val, 64, wConfigPath.c_str());
        int width  = _wtoi(val);
        GetPrivateProfileStringW(wname.c_str(), L"Height", L"", val, 64, wConfigPath.c_str());
        int height = _wtoi(val);
        GetPrivateProfileStringW(wname.c_str(), L"X",      L"", val, 64, wConfigPath.c_str());
        int x      = _wtoi(val);
        GetPrivateProfileStringW(wname.c_str(), L"Y",      L"", val, 64, wConfigPath.c_str());
        int y      = _wtoi(val);

        std::wstring imgPath = GetExeDirectory() + L"\\" + UTF8ToWString(WEAPON_IMAGE_DIR) + L"\\" + wname + L".png";
        Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(imgPath.c_str());
        if (!bmp || bmp->GetLastStatus() != Ok) continue;

        WeaponData wd;
        wd.ref_bmp = bmp;
        wd.monitor = { x, y, x + width, y + height };
        weapons_data[name] = wd;
    }
    return true;
}

double CalculateImageDifference(int width, int height, const BYTE* ref, const BYTE* screen) {
    long long sum_diff = 0;
    int total = width * height * 4;
    for (int i = 0; i < total; ++i) {
        sum_diff += std::abs((int)ref[i] - (int)screen[i]);
    }
    return (double)sum_diff / total; 
}
std::string ScanWeapon();

DWORD WINAPI ScanThreadProc(LPVOID) {
    std::string result = ScanWeapon();
    last_detected = result;
    if (g_hwnd) PostMessage(g_hwnd, WM_APP+1, result.empty() ? 0 : 1, 0);
    return 0;
}

std::string ScanWeapon() {
    if (weapons_data.empty()) {
        LoadWeaponConfigs();
        if (weapons_data.empty()) return "";
    }
    HDC hdcScreen = GetDC(NULL);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    std::string best_match = "";
    double best_score = 999999.0;

    for (auto& [name, data] : weapons_data) {
        RECT rc = data.monitor;
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        HBITMAP hBitmap = CreateCompatibleBitmap(hdcScreen, w, h);
        HBITMAP hOld = (HBITMAP)SelectObject(hdcMem, hBitmap);
        BitBlt(hdcMem, 0, 0, w, h, hdcScreen, rc.left, rc.top, SRCCOPY);
        BITMAPINFOHEADER bi = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
        std::vector<BYTE> screen_bits(w * h * 4);
        GetDIBits(hdcMem, hBitmap, 0, h, screen_bits.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);
        Gdiplus::Bitmap* refBmp = data.ref_bmp;
        Gdiplus::Rect rect(0, 0, refBmp->GetWidth(), refBmp->GetHeight());
        Gdiplus::BitmapData bmpData;
        if (refBmp->LockBits(&rect, ImageLockModeRead, PixelFormat32bppARGB, &bmpData) == Ok) {
            std::vector<BYTE> ref_bits(w * h * 4);
            BYTE* src = (BYTE*)bmpData.Scan0;
            int stride = bmpData.Stride;
            for (int y2 = 0; y2 < h; ++y2) {
                for (int x2 = 0; x2 < w; ++x2) {
                    int srcIdx = y2 * stride + x2 * 4;
                    int dstIdx = (y2 * w + x2) * 4;
                    ref_bits[dstIdx + 0] = src[srcIdx + 0]; 
                    ref_bits[dstIdx + 1] = src[srcIdx + 1]; 
                    ref_bits[dstIdx + 2] = src[srcIdx + 2]; 
                    ref_bits[dstIdx + 3] = src[srcIdx + 3]; 
                }
            }
            refBmp->UnlockBits(&bmpData);
            double current_score = CalculateImageDifference(w, h, ref_bits.data(), screen_bits.data());
            if (current_score < best_score) {
                best_score = current_score;
                best_match = name;
            }
        }
        SelectObject(hdcMem, hOld);
        DeleteObject(hBitmap);
    }
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);

    if (best_score > 60.0) {
        return "";
    }

    return best_match;
}

void AutoLoadDetected() {
    if (last_detected.empty()) return;
    
    int v, h, d;
    if (LoadConfigValues(last_detected, v, h, d)) {
        vertical_force = v; 
        horizontal_force = h; 
        delay_ms = d;
        strcpy_s(config_name_buf, sizeof(config_name_buf), last_detected.c_str());
    }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_NCHITTEST: {
        if (is_hidden) return HTTRANSPARENT; 
        
        if (g_drag_area)
            return HTCAPTION;
        else
            return HTCLIENT;
    }
    case WM_ERASEBKGND:
        return TRUE;
    case WM_APP:
        PostMessage(hWnd, WM_USER, 0, 0);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {

    Gdiplus::GdiplusStartupInput gdiplusInput;
    ULONG_PTR gdiplusToken;
    GdiplusStartup(&gdiplusToken, &gdiplusInput, NULL);
    weapons_loaded = LoadWeaponConfigs();
    config_list_cache = LoadConfigList();
    if (!config_list_cache.empty())
        strcpy_s(config_name_buf, config_list_cache[0].c_str());
    WNDCLASSEXW wc = { sizeof(WNDCLASSEXW), CS_OWNDC, WndProc, 0L, 0L, hInstance,
                       NULL, NULL, NULL, NULL, L"ImGui Overlay", NULL };
    RegisterClassExW(&wc);
    int winW = 400, winH = 440;
    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"Recoil Overlay",
        WS_POPUP,
        100, 100, winW, winH,
        NULL, NULL, hInstance, NULL);
    g_hwnd = hwnd;
    SetLayeredWindowAttributes(hwnd, RGB(0, 255, 0), 0, LWA_COLORKEY);
    HDC hdc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd = { sizeof(PIXELFORMATDESCRIPTOR), 1,
        PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
        PFD_TYPE_RGBA, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 8, 0,
        PFD_MAIN_PLANE, 0, 0, 0, 0 };
    int pf = ChoosePixelFormat(hdc, &pfd);
    SetPixelFormat(hdc, pf, &pfd);
    HGLRC hglrc = wglCreateContext(hdc);
    wglMakeCurrent(hdc, hglrc);
    ReleaseDC(hwnd, hdc);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.IniFilename = NULL;
    ImGui::StyleColorsDark();

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplOpenGL3_Init("#version 130");
    CreateThread(NULL, 0, RecoilThreadProc, NULL, 0, NULL);
    hKeyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, LowLevelKeyboardProc, hInstance, 0);
    bool done = false;
    bool scan_requested = false;
    bool scan_finished = false;
    bool scan_success = false;
    std::string scan_result;
    std::string status_msg;
    while (!done) {
        MSG msg;
        while (PeekMessage(&msg, NULL, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
                done = true;
            if (msg.message == WM_USER)
                scan_requested = true;
            if (msg.message == WM_APP+1) { 
                scan_finished = true;
                scan_success = (msg.wParam != 0);
            }
            if (msg.message == WM_APP+2) {
                is_hidden = !is_hidden; 
            }
        }
        if (done) break;
        if (scan_requested) {
            scan_requested = false;
            CreateThread(NULL, 0, ScanThreadProc, NULL, 0, NULL);
        }
        if (scan_finished) {
            scan_finished = false;
            if (scan_success) {
                scan_result = last_detected;
                status_msg = "Detected: " + last_detected;
                AutoLoadDetected(); 
            } else {
                scan_result = "None";
                status_msg = "Nothing detected";
                
                vertical_force = 0;
                horizontal_force = 0;
                delay_ms = 0;
                strcpy_s(config_name_buf, sizeof(config_name_buf), "");
            }
        }
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        if (!is_hidden) {
            ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2((float)winW, (float)winH), ImGuiCond_Always);

            ImGui::Begin("Recoil Control", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

            ImGui::Text("Recoil Settings");
            ImGui::SliderInt("Vertical Force", &vertical_force, 0, 40);
            ImGui::SliderInt("Horizontal Force", &horizontal_force, -10, 10);
            ImGui::SliderInt("Delay (ms)", &delay_ms, 0, 30);
            ImGui::Checkbox("Recoil Enabled", &recoil_enabled);

            ImGui::Separator();
            ImGui::Text("Config Profile");
            ImGui::InputText("Name", config_name_buf, IM_ARRAYSIZE(config_name_buf));
            if (ImGui::Button("Save")) {
                SaveConfig(config_name_buf, vertical_force, horizontal_force, delay_ms);
                config_list_cache = LoadConfigList();
                status_msg = "Saved '" + std::string(config_name_buf) + "'";
            }
            ImGui::SameLine();
            if (ImGui::Button("Load")) {
                int v, h, d;
                if (LoadConfigValues(config_name_buf, v, h, d)) {
                    vertical_force = v; horizontal_force = h; delay_ms = d;
                    status_msg = "Loaded '" + std::string(config_name_buf) + "'";
                } else {
                    status_msg = "Config not found";
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Delete")) {
                DeleteConfig(config_name_buf);
                config_list_cache = LoadConfigList();
                status_msg = "Deleted '" + std::string(config_name_buf) + "'";
            }

            if (ImGui::BeginCombo("Saved Configs", config_name_buf)) {
                for (auto& name : config_list_cache) {
                    bool is_selected = (name == config_name_buf);
                    if (ImGui::Selectable(name.c_str(), is_selected)) {
                        strcpy_s(config_name_buf, name.c_str());
                        int v, h, d;
                        if (LoadConfigValues(name, v, h, d)) {
                            vertical_force = v; horizontal_force = h; delay_ms = d;
                        }
                    }
                    if (is_selected) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            ImGui::Separator();
            ImGui::Text("Weapon Detection");
            if (ImGui::Button("Scan Now (F2)")) {
                scan_requested = true;
            }
            
            ImGui::Checkbox("Debug Screenshots", &debug_mode);

            if (!status_msg.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0,1,0,1), "%s", status_msg.c_str());
            }

            ImGui::Text("Last detected: %s", last_detected.empty() ? "none" : last_detected.c_str());
            if (!scan_result.empty()) {
                ImGui::TextColored(ImVec4(1,1,0,1), "Scan result: %s", scan_result.c_str());
            }

            g_drag_area = !ImGui::IsAnyItemHovered();
            ImGui::End();
        } else {
            g_drag_area = false;
        }
        ImGui::Render();
        HDC hdc_render = GetDC(hwnd);
        glClearColor(0.0f, 1.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SwapBuffers(hdc_render);
        ReleaseDC(hwnd, hdc_render);

        Sleep(1);
    }

    UnhookWindowsHookEx(hKeyboardHook);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(hglrc);
    DestroyWindow(hwnd);
    for (auto& pair : weapons_data) delete pair.second.ref_bmp;
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return 0;
}