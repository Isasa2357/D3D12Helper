#include "BackgroundImage.hpp"
#include "Capture.hpp"
#include <commdlg.h>
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <charconv>
#include <iostream>
#include <string_view>

namespace {
constexpr int viewWidth = 800, viewHeight = 450;
constexpr DWORD windowStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
enum class View { Composite, Original, Matte };

struct Preview {
    explicit Preview(Keyer& processor) : keyer(processor) {}
    Keyer& keyer;
    HWND captureButton{}, capturePath{};
    HWND window{}, tolerance{}, cleanup{}, chooseImage{}, mode{}, values{};
    BackgroundImage background;
    CpuImage input, display;
    ChromaKeyDesc settings{};
    RECT picture{};
    bool dirty = true;

    ~Preview() { if (window && IsWindow(window)) DestroyWindow(window); }

    View CurrentView() const { return static_cast<View>(SendMessageW(mode, CB_GETCURSEL, 0, 0)); }

    HWND Control(const wchar_t* type, const wchar_t* label, DWORD style, int x, int y, int w, int h) {
        HWND child = CreateWindowW(type, label, WS_VISIBLE | WS_CHILD | style, x, y, w, h,
                                   window, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!child) throw std::runtime_error("Cannot create preview controls");
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        return child;
    }

    void Open() {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
        if (!InitCommonControlsEx(&controls)) throw std::runtime_error("Cannot initialize trackbars");
        WNDCLASSW cls{};
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"WebcamChromaKeySample";
        cls.lpfnWndProc = WindowProc;
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        if (!RegisterClassW(&cls)) throw std::runtime_error("Cannot register preview window");
        RECT size{0, 0, viewWidth, viewHeight + 128};
        AdjustWindowRect(&size, windowStyle, FALSE);
        window = CreateWindowW(cls.lpszClassName, L"Webcam chroma key", windowStyle | WS_CLIPCHILDREN,
            CW_USEDEFAULT, CW_USEDEFAULT, size.right-size.left, size.bottom-size.top,
            nullptr, nullptr, cls.hInstance, this);
        if (!window) throw std::runtime_error("Cannot create preview window");
        Control(L"STATIC", L"Hue tolerance (degrees)", 0, 10, viewHeight + 8, 220, 18);
        tolerance = Control(TRACKBAR_CLASSW, L"", TBS_NOTICKS, 8, viewHeight + 28, 235, 28);
        SendMessageW(tolerance, TBM_SETRANGE, TRUE, MAKELPARAM(0, 60));
        SendMessageW(tolerance, TBM_SETPOS, TRUE, 20);
        cleanup = Control(L"BUTTON", L"Remove isolated dots", BS_AUTOCHECKBOX, 253, viewHeight + 17, 150, 28);
        SendMessageW(cleanup, BM_SETCHECK, BST_CHECKED, 0);
        chooseImage = Control(L"BUTTON", L"Open background...", BS_PUSHBUTTON, 410, viewHeight + 14, 147, 30);
        mode = Control(L"COMBOBOX", L"", CBS_DROPDOWNLIST, 570, viewHeight + 16, 218, 110);
        for (auto label : {L"Composite", L"Original camera", L"Matte (white = foreground)"})
            SendMessageW(mode, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(mode, CB_SETCURSEL, 0, 0);
        values = Control(L"STATIC", L"", 0, 10, viewHeight + 64, 775, 22);
        captureButton = Control(L"BUTTON", L"Capture", BS_PUSHBUTTON | WS_DISABLED, 10, viewHeight + 89, 92, 28);
        capturePath = Control(L"STATIC", L"", SS_PATHELLIPSIS | SS_NOPREFIX, 114, viewHeight + 96, 670, 22);
        UpdateSettings();
        ShowWindow(window, SW_SHOW);
    }

    void UpdateSettings() {
        settings.tolerance = static_cast<float>(SendMessageW(tolerance, TBM_GETPOS, 0, 0));
        settings.softness = 0.0f;
        settings.outputMode = ChromaKeyOutputMode::HueMatte;
        wchar_t text[180];
        swprintf_s(text, L"Click the background to pick its color.    RGB (%d, %d, %d)     Hue tolerance +/- %.0f degrees",
            int(settings.keyColor[0]*255 + .5f), int(settings.keyColor[1]*255 + .5f),
            int(settings.keyColor[2]*255 + .5f), settings.tolerance);
        SetWindowTextW(values, text);
        dirty = true;
    }

    void ChooseBackground() {
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = window;
        dialog.lpstrFilter = L"Image files\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff\0All files\0*.*\0";
        dialog.lpstrFile = path;
        dialog.nMaxFile = _countof(path);
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&dialog)) {
            if (CommDlgExtendedError())
                MessageBoxW(window, L"Cannot open the file picker.", L"Background image", MB_ICONERROR);
            return;
        }
        try {
            background.Load(path);
            dirty = true;
        } catch (const std::exception& ex) {
            MessageBoxA(window, ex.what(), "Background image", MB_ICONERROR);
        }
    }

    void Pick(POINT point) {
        if (!PtInRect(&picture, point) || input.pixels.empty()) return;
        int x = (point.x - picture.left) * input.width / (picture.right - picture.left);
        int y = (point.y - picture.top) * input.height / (picture.bottom - picture.top);
        const auto* bgra = input.pixels.data() + size_t(y) * input.planes[0].rowPitch + x * 4;
        const int brightest = std::max({bgra[0], bgra[1], bgra[2]});
        const int range = brightest - std::min({bgra[0], bgra[1], bgra[2]});
        if (range < 8 || range * 10 < brightest) {
            SetWindowTextW(values, L"Too little color at this point. Click a more saturated part of the background.");
            return;
        }
        for (int i = 0; i < 3; ++i) settings.keyColor[i] = bgra[2-i] / 255.0f;
        UpdateSettings();
    }

    void MakeOutput(View view, CpuImage& output, std::vector<BYTE>* overwriteMask = nullptr) {
        if (overwriteMask) overwriteMask->resize(size_t(input.width) * input.height);
        const CpuImage mask = keyer.Run(input, settings);
        const bool removeDots = SendMessageW(cleanup, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const CpuImage* bg = view == View::Composite ? &background.Fit(input.width, input.height) : nullptr;
        if (output.width != input.width || output.height != input.height)
            output = CreateCpuImage(input.width, input.height, DXGI_FORMAT_B8G8R8A8_UNORM);
        const auto pitch = mask.planes[0].rowPitch;
        for (UINT y = 0; y < input.height; ++y) {
            const auto* maskRow = mask.pixels.data() + size_t(y) * pitch;
            const auto* cameraRow = input.pixels.data() + size_t(y) * input.planes[0].rowPitch;
            const auto* bgRow = bg ? bg->pixels.data() + size_t(y) * bg->planes[0].rowPitch : nullptr;
            auto* dst = output.pixels.data() + size_t(y) * output.planes[0].rowPitch;
            for (UINT x = 0; x < input.width; ++x) {
                const auto* center = maskRow + 4*x;
                BYTE value = *center;
                // Only flip a one-pixel island surrounded on all sides by the opposite mask value.
                if (removeDots && x > 0 && x+1 < input.width && y > 0 && y+1 < input.height) {
                    const auto* above = center - pitch;
                    const auto* below = center + pitch;
                    if (center[-4] != value && center[4] != value &&
                        above[-4] != value && above[0] != value && above[4] != value &&
                        below[-4] != value && below[0] != value && below[4] != value)
                        value = center[-4];
                }
                if (overwriteMask) (*overwriteMask)[size_t(y) * input.width + x] = value ? 0 : 255;
                if (bgRow) {
                    const auto* row = value ? cameraRow : bgRow;
                    std::memcpy(dst + 4*x, row + 4*x, 4);
                } else {
                    std::memset(dst + 4*x, value, 3);
                    dst[4*x + 3] = 255;
                }
            }
        }
    }

    void CaptureFrame() {
        if (input.pixels.empty()) return;
        try {
            CpuImage composite;
            std::vector<BYTE> overwriteMask;
            // Input and settings are owned by this UI thread throughout the capture.
            MakeOutput(View::Composite, composite, &overwriteMask);
            const auto folder = capture::Save(input, composite, overwriteMask);
            SetWindowTextW(capturePath, folder.c_str());
            std::wcout << L"Capture saved to " << folder.c_str() << L'\n';
        } catch (const std::exception& ex) {
            SetWindowTextW(capturePath, L"Capture failed");
            MessageBoxA(window, ex.what(), "Capture failed", MB_ICONERROR);
        }
    }

    void Render() {
        const auto view = CurrentView();
        if (view == View::Original) display = input;
        else MakeOutput(view, display);
        if (!IsWindowEnabled(captureButton)) EnableWindow(captureButton, TRUE);
        double scale = std::min(double(viewWidth)/display.width, double(viewHeight)/display.height);
        int w = std::max(1, int(display.width * scale)), h = std::max(1, int(display.height * scale));
        picture = {(viewWidth-w)/2, (viewHeight-h)/2, (viewWidth-w)/2+w, (viewHeight-h)/2+h};
        RECT area{0, 0, viewWidth, viewHeight};
        InvalidateRect(window, &area, FALSE);
        dirty = false;
    }

    void Paint(HWND hwnd) const {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT area{0, 0, viewWidth, viewHeight};
        int saved = SaveDC(dc);
        ExcludeClipRect(dc, picture.left, picture.top, picture.right, picture.bottom);
        FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        RestoreDC(dc, saved);
        if (!display.pixels.empty()) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = display.width;
            info.bmiHeader.biHeight = -static_cast<LONG>(display.height);
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, picture.left, picture.top, picture.right-picture.left, picture.bottom-picture.top,
                0, 0, display.width, display.height, display.pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
    }

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<Preview*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) {
            switch (msg) {
            case WM_PAINT: self->Paint(hwnd); return 0;
            case WM_LBUTTONDOWN: self->Pick({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}); return 0;
            case WM_HSCROLL: self->UpdateSettings(); return 0;
            case WM_COMMAND:
                if (reinterpret_cast<HWND>(lp) == self->captureButton && HIWORD(wp) == BN_CLICKED)
                    self->CaptureFrame();
                if (reinterpret_cast<HWND>(lp) == self->mode && HIWORD(wp) == CBN_SELCHANGE)
                    self->UpdateSettings();
                if (reinterpret_cast<HWND>(lp) == self->cleanup && HIWORD(wp) == BN_CLICKED)
                    self->dirty = true;
                if (reinterpret_cast<HWND>(lp) == self->chooseImage && HIWORD(wp) == BN_CLICKED)
                    self->ChooseBackground();
                return 0;
            case WM_DESTROY: PostQuitMessage(0); return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

void Run(unsigned index) {
    webcam::Camera camera;
    camera.Open(index);
    Keyer keyer;
    Preview preview(keyer);
    preview.Open();
    HANDLE ready = camera.Ready();
    for (;;) {
        DWORD result = MsgWaitForMultipleObjectsEx(1, &ready, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (result == WAIT_FAILED) throw std::runtime_error("Error waiting for webcam");
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return;
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                DestroyWindow(preview.window);
                continue;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (result == WAIT_OBJECT_0) {
            if (camera.Receive(preview.input, [](UINT w, UINT h) { return CreateCpuImage(w, h, DXGI_FORMAT_B8G8R8A8_UNORM); }))
                preview.dirty = true;
            camera.Request();
        }
        if (preview.dirty && !preview.input.pixels.empty()) preview.Render();
    }
}
} // namespace

int main(int argc, char** argv) {
    unsigned index = 0;
    if (argc > 1) {
        std::string_view arg(argv[1]);
        auto parsed = std::from_chars(arg.data(), arg.data() + arg.size(), index);
        if (argc != 2 || parsed.ec != std::errc{} || parsed.ptr != arg.data() + arg.size()) {
            std::cerr << "Usage: " << argv[0] << " [zero-based webcam index]\n";
            return 2;
        }
    }
    try {
        webcam::Check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "Initialize COM");
        struct ComScope { ~ComScope() { CoUninitialize(); } } com;
        webcam::Check(MFStartup(MF_VERSION), "Start Media Foundation");
        struct MfScope { ~MfScope() { MFShutdown(); } } mf;
        Run(index);
    } catch (const std::exception& ex) {
        std::cerr << ex.what() << '\n';
        return 1;
    }
    return 0;
}
