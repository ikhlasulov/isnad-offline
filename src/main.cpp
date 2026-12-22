#include "mainwindow.h"
#include "hadith.h"
#include "localize.h"
#include "render.h"
#include "resource.h"
#include "settings.h"
#include "util.h"

#include <commctrl.h>

#include <string>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    const std::wstring dataDir = dataDirectory();
    const std::wstring settingsPath = dataDir + L"\\settings.json";

    AppSettings settings;
    settings.load(settingsPath);
    settings.clamp();
    setUiLanguage(settings.language);

    const std::wstring appTitle = tr(L"Иснад", L"Isnad");

    HANDLE mutex =
        CreateMutexW(nullptr, FALSE, L"Local\\IsnadSingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = nullptr;
        for (int attempt = 0; attempt < 60; ++attempt) {
            existing = FindWindowW(MainWindow::className(), nullptr);
            if (existing) break;
            Sleep(50);
        }
        if (existing) {
            const UINT showMessage = MainWindow::showWindowMessage();
            if (showMessage != 0) {
                PostMessageW(existing, showMessage, 0, 0);
            }
            if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
            else ShowWindow(existing, SW_SHOW);
            SetForegroundWindow(existing);
        } else {
            const std::wstring message =
                tr(L"Иснад уже запущен.", L"Isnad is already running.");
            MessageBoxW(nullptr, message.c_str(), appTitle.c_str(),
                        MB_OK | MB_ICONINFORMATION);
        }
        CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES | ICC_TAB_CLASSES | ICC_BAR_CLASSES
        | ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES | ICC_LINK_CLASS
        | ICC_TREEVIEW_CLASSES;
    InitCommonControlsEx(&controls);

    if (!loadRichEditLibrary()) {
        const std::wstring message = tr(
            L"Не удалось загрузить системный компонент RichEdit "
            L"(Msftedit.dll / Riched20.dll).\n\n"
            L"Установите обновление Windows или переустановите "
            L"программу.",
            L"Could not load the system RichEdit component "
            L"(Msftedit.dll / Riched20.dll).\n\n"
            L"Install a Windows update or reinstall the program.");
        MessageBoxW(nullptr, message.c_str(), appTitle.c_str(),
                    MB_OK | MB_ICONERROR);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    HadithData data;
    if (!data.loadFromResources(GetModuleHandleW(nullptr))) {
        const std::wstring message = tr(
            L"Не удалось загрузить встроенные данные сборников "
            L"хадисов.\n\n"
            L"Файл программы повреждён — скачайте его заново.",
            L"Could not load the built-in hadith collection data.\n\n"
            L"The program file is damaged — download it again.");
        MessageBoxW(nullptr, message.c_str(), appTitle.c_str(),
                    MB_OK | MB_ICONERROR);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    MainWindow window(instance, &settings, &data, settingsPath);
    if (!window.create(showCommand)) {
        const std::wstring message = tr(
            L"Не удалось создать главное окно программы.",
            L"Could not create the main program window.");
        MessageBoxW(nullptr, message.c_str(), appTitle.c_str(),
                    MB_OK | MB_ICONERROR);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    HACCEL accelerators =
        LoadAcceleratorsW(instance, MAKEINTRESOURCEW(IDR_ACCEL));

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (accelerators
            && TranslateAcceleratorW(window.hwnd(), accelerators, &message)) {
            continue;
        }
        bool handled = false;
        if (message.message == WM_KEYDOWN && message.wParam == VK_TAB
            && message.hwnd != nullptr) {
            // Only Tab / Shift+Tab go through the dialog manager (focus
            // traversal). Other keys are dispatched normally so controls such
            // as the search box receive Enter.
            handled = IsDialogMessageW(window.hwnd(), &message) != FALSE;
        }
        if (!handled) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (accelerators) DestroyAcceleratorTable(accelerators);

    if (mutex) CloseHandle(mutex);
    return static_cast<int>(message.wParam);
}
