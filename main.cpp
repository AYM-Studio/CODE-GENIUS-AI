#include <windows.h>
#include "resource.h"
#ifndef IDI_ICON2
#define IDI_ICON2 102
#endif
#include <winhttp.h>
#include <commdlg.h>

#include <string>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <cstring>
#include <thread>
#include <atomic>
#include <memory>
#include <new>
#include <utility>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "comdlg32.lib")

#define ID_LANG       101
#define ID_REQUEST    102
#define ID_OFFLINE    103
#define ID_ONLINE     104
#define ID_COPY       105
#define ID_SAVE       106
#define ID_CLEAR      107
#define ID_OUTPUT     108
#define ID_STATUS     109

#define WM_API_RESULT (WM_APP + 1)

const wchar_t* SUPABASE_PATH =
L"/functions/v1/code-genius-ai";

HWND hLang = NULL;
HWND hRequest = NULL;
HWND hOutput = NULL;
HWND hStatus = NULL;
HWND hOnlineButton = NULL;
HWND hTitle = NULL;

HFONT hTitleFont = NULL;
HFONT hNormalFont = NULL;
HFONT hButtonFont = NULL;
HFONT hOutputFont = NULL;

HBRUSH hBackgroundBrush = NULL;
HBRUSH hEditBrush = NULL;
HBRUSH hBlueBrush = NULL;

std::atomic<bool> g_busy(false);
std::atomic<bool> g_closing(false);

// --------------------------------------------------
// TEXT HELPERS
// --------------------------------------------------

std::string GetText(HWND h)
{
    int n = GetWindowTextLengthA(h);

    if (n <= 0)
        return "";

    std::string result(n + 1, '\0');

    GetWindowTextA(h, &result[0], n + 1);

    result.resize(n);
    return result;
}

std::string JsonEscape(const std::string& s)
{
    std::string result;

    for (unsigned char c : s)
    {
        if (c == '"')
            result += "\\\"";
        else if (c == '\\')
            result += "\\\\";
        else if (c == '\n')
            result += "\\n";
        else if (c == '\r')
            result += "\\r";
        else if (c == '\t')
            result += "\\t";
        else if (c >= 32)
            result += (char)c;
    }

    return result;
}

std::string ExtractJsonStringField(
    const std::string& json,
    const std::string& field)
{
    std::string search = "\"" + field + "\"";

    size_t p = json.find(search);

    if (p == std::string::npos)
        return "";

    p = json.find(':', p + search.length());

    if (p == std::string::npos)
        return "";

    p = json.find('"', p + 1);

    if (p == std::string::npos)
        return "";

    ++p;

    std::string result;
    bool escaped = false;

    for (; p < json.size(); ++p)
    {
        char c = json[p];

        if (escaped)
        {
            if (c == 'n')
                result += '\n';
            else if (c == 'r')
                result += '\r';
            else if (c == 't')
                result += '\t';
            else if (c == '"' || c == '\\' || c == '/')
                result += c;
            else
                result += c;

            escaped = false;
        }
        else if (c == '\\')
        {
            escaped = true;
        }
        else if (c == '"')
        {
            break;
        }
        else
        {
            result += c;
        }
    }

    return result;
}

std::string ExtractAIText(const std::string& json)
{
    std::string text =
        ExtractJsonStringField(json, "text");

    if (!text.empty())
        return text;

    std::string message =
        ExtractJsonStringField(json, "message");

    std::string prompt =
        ExtractJsonStringField(json, "prompt");

    if (!message.empty())
    {
        if (!prompt.empty())
            return message + "\n\nRequest received:\n" + prompt;

        return message;
    }

    std::string error =
        ExtractJsonStringField(json, "error");

    if (!error.empty())
        return "Supabase error:\n" + error;

    return "Supabase response:\n\n" + json;
}

// --------------------------------------------------
// SUPABASE ONLINE REQUEST
// --------------------------------------------------

std::string SupabaseRequest(const std::string& prompt)
{
    char key[1024] = {};

    DWORD size = GetEnvironmentVariableA(
        "CODE_GENIUS_SUPABASE_KEY",
        key,
        sizeof(key));

    if (size == 0)
    {
        return
            "Supabase key not found.\n\n"
            "Set the Windows environment variable:\n"
            "CODE_GENIUS_SUPABASE_KEY\n\n"
            "Then reopen Visual Studio.";
    }

    if (size >= sizeof(key))
        return "The Supabase key is too long.";

    std::string keyString = key;

    while (!keyString.empty() &&
        (keyString.back() == '\r' ||
            keyString.back() == '\n' ||
            keyString.back() == ' '))
    {
        keyString.pop_back();
    }

    if (keyString.empty())
        return "The Supabase key is empty.";

    int needed = MultiByteToWideChar(
        CP_UTF8,
        0,
        keyString.c_str(),
        -1,
        NULL,
        0);

    if (needed <= 0)
        return "Could not read the Supabase key.";

    std::wstring wideKey(needed, L'\0');

    MultiByteToWideChar(
        CP_UTF8,
        0,
        keyString.c_str(),
        -1,
        &wideKey[0],
        needed);

    wideKey.resize(needed - 1);

    std::string body =
        "{\"prompt\":\"" + JsonEscape(prompt) + "\"}";

    HINTERNET session = WinHttpOpen(
        L"CODE GENIUS AI",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0);

    if (!session)
    {
        return "Could not start internet connection.\n"
            "Windows error: " + std::to_string(GetLastError());
    }

    WinHttpSetTimeouts(session, 30000, 30000, 30000, 120000);

    HINTERNET connection = WinHttpConnect(
        session,
        L"ttgmdptaxrhzqcfmbftl.supabase.co",
        INTERNET_DEFAULT_HTTPS_PORT,
        0);

    if (!connection)
    {
        DWORD error = GetLastError();
        WinHttpCloseHandle(session);

        return "Could not connect to Supabase.\n"
            "Windows error: " + std::to_string(error);
    }

    HINTERNET request = WinHttpOpenRequest(
        connection,
        L"POST",
        SUPABASE_PATH,
        NULL,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE);

    if (!request)
    {
        DWORD error = GetLastError();

        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);

        return "Could not create API request.\n"
            "Windows error: " + std::to_string(error);
    }

    std::wstring headers =
        L"Content-Type: application/json\r\n"
        L"apikey: " + wideKey + L"\r\n";

    BOOL sent = WinHttpSendRequest(
        request,
        headers.c_str(),
        (DWORD)-1L,
        (LPVOID)body.c_str(),
        (DWORD)body.size(),
        (DWORD)body.size(),
        0);

    DWORD sendError =
        sent ? ERROR_SUCCESS : GetLastError();

    BOOL received = FALSE;
    DWORD receiveError = ERROR_SUCCESS;

    if (sent)
    {
        received = WinHttpReceiveResponse(request, NULL);

        if (!received)
            receiveError = GetLastError();
    }

    std::string response;
    DWORD status = 0;

    if (received)
    {
        DWORD statusSize = sizeof(status);

        WinHttpQueryHeaders(
            request,
            WINHTTP_QUERY_STATUS_CODE |
            WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status,
            &statusSize,
            WINHTTP_NO_HEADER_INDEX);

        char buffer[8192];
        DWORD downloaded = 0;

        do
        {
            downloaded = 0;

            if (!WinHttpReadData(
                request,
                buffer,
                sizeof(buffer),
                &downloaded))
            {
                response += "\nCould not read the full response.";
                break;
            }

            if (downloaded > 0)
                response.append(buffer, downloaded);

        } while (downloaded > 0);
    }
    else
    {
        if (!sent)
        {
            response = "WinHttpSendRequest failed.\n"
                "Windows error: " + std::to_string(sendError);
        }
        else
        {
            response = "WinHttpReceiveResponse failed.\n"
                "Windows error: " + std::to_string(receiveError);
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);

    if (status >= 200 && status < 300)
        return ExtractAIText(response);

    if (status != 0)
    {
        return "Supabase API error HTTP " +
            std::to_string(status) + ":\n" + response;
    }

    return response.empty()
        ? "The internet request failed. Check your connection."
        : response;
}

// --------------------------------------------------
// OFFLINE CODE GENERATOR
// --------------------------------------------------

std::string OfflineGenerate(
    std::string language,
    std::string request)
{
    std::transform(
        request.begin(),
        request.end(),
        request.begin(),
        [](unsigned char c)
        {
            return (char)tolower(c);
        });

    if (language == "Python")
    {
        if (request.find("calculator") != std::string::npos)
        {
            return
                "a = float(input('First number: '))\n"
                "op = input('Operator (+ - * /): ')\n"
                "b = float(input('Second number: '))\n"
                "if op == '+': print(a + b)\n"
                "elif op == '-': print(a - b)\n"
                "elif op == '*': print(a * b)\n"
                "elif op == '/' and b != 0: print(a / b)\n"
                "else: print('Invalid operation')\n";
        }

        if (request.find("game") != std::string::npos)
        {
            return
                "import random\n"
                "secret = random.randint(1, 10)\n"
                "guess = int(input('Guess a number: '))\n"
                "if guess == secret:\n"
                "    print('You win!')\n"
                "else:\n"
                "    print('Try again!')\n";
        }

        if (request.find("loop") != std::string::npos)
        {
            return
                "for i in range(1, 11):\n"
                "    print(i)\n";
        }

        return "print('Hello, World!')\n";
    }

    if (language == "C++")
    {
        return
            "#include <iostream>\n"
            "int main() {\n"
            "    std::cout << \"Hello, World!\";\n"
            "    return 0;\n"
            "}\n";
    }

    if (language == "HTML")
    {
        return
            "<!DOCTYPE html>\n"
            "<html>\n"
            "<head>\n"
            "<title>My Website</title>\n"
            "</head>\n"
            "<body>\n"
            "<h1>Welcome!</h1>\n"
            "<p>My first website.</p>\n"
            "</body>\n"
            "</html>\n";
    }

    if (language == "JavaScript")
        return "alert('Hello, World!');\n";

    if (language == "Java")
    {
        return
            "public class Main {\n"
            " public static void main(String[] args) {\n"
            "  System.out.println(\"Hello, World!\");\n"
            " }\n"
            "}\n";
    }

    if (language == "C#")
    {
        return
            "using System;\n"
            "class Program {\n"
            " static void Main() {\n"
            "  Console.WriteLine(\"Hello, World!\");\n"
            " }\n"
            "}\n";
    }

    if (language == "CSS")
    {
        return
            "body {\n"
            " background-color: #050914;\n"
            " color: white;\n"
            " font-family: Arial;\n"
            "}\n";
    }

    if (language == "PHP")
        return "<?php\necho 'Hello, World!';\n?>\n";

    return "// No template available.";
}

// --------------------------------------------------
// LANGUAGE SELECTION
// --------------------------------------------------

std::string SelectedLanguage()
{
    int index = (int)SendMessageA(
        hLang,
        CB_GETCURSEL,
        0,
        0);

    if (index == CB_ERR)
        return "Python";

    char name[100] = {};

    SendMessageA(
        hLang,
        CB_GETLBTEXT,
        index,
        (LPARAM)name);

    return name;
}

// --------------------------------------------------
// COPY AND SAVE
// --------------------------------------------------

void CopyCode(HWND window)
{
    std::string text = GetText(hOutput);

    if (text.empty())
        return;

    if (!OpenClipboard(window))
        return;

    EmptyClipboard();

    HGLOBAL memory = GlobalAlloc(
        GMEM_MOVEABLE,
        text.size() + 1);

    if (memory)
    {
        char* data = (char*)GlobalLock(memory);

        if (data)
        {
            memcpy(
                data,
                text.c_str(),
                text.size() + 1);

            GlobalUnlock(memory);

            if (!SetClipboardData(CF_TEXT, memory))
                GlobalFree(memory);
        }
        else
        {
            GlobalFree(memory);
        }
    }

    CloseClipboard();
}

void SaveCode(HWND window)
{
    std::string text = GetText(hOutput);

    if (text.empty())
        return;

    char filename[MAX_PATH] = "generated_code.txt";

    OPENFILENAMEA dialog = {};

    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFile = filename;
    dialog.nMaxFile = MAX_PATH;

    dialog.lpstrFilter =
        "Text Files (*.txt)\0*.txt\0"
        "All Files (*.*)\0*.*\0";

    dialog.Flags =
        OFN_OVERWRITEPROMPT |
        OFN_PATHMUSTEXIST;

    if (GetSaveFileNameA(&dialog))
    {
        std::ofstream file(
            filename,
            std::ios::binary);

        if (file)
        {
            file << text;

            MessageBoxA(
                window,
                "Your code was saved successfully.",
                "CODE GENIUS AI",
                MB_OK | MB_ICONINFORMATION);
        }
        else
        {
            MessageBoxA(
                window,
                "Could not save the file.",
                "CODE GENIUS AI",
                MB_OK | MB_ICONERROR);
        }
    }
}

// --------------------------------------------------
// BLUE + BLACK DESIGN
// --------------------------------------------------

void SetControlFont(HWND control, HFONT font)
{
    if (control && font)
    {
        SendMessageA(
            control,
            WM_SETFONT,
            (WPARAM)font,
            TRUE);
    }
}

HWND CreateLabel(
    HWND parent,
    const char* text,
    int x,
    int y,
    int width,
    int height,
    HFONT font)
{
    HWND control = CreateWindowA(
        "STATIC",
        text,
        WS_VISIBLE | WS_CHILD,
        x, y, width, height,
        parent,
        NULL,
        NULL,
        NULL);

    SetControlFont(control, font);

    return control;
}

HWND CreateBlueButton(
    HWND parent,
    const char* text,
    int x,
    int y,
    int width,
    int height,
    int id)
{
    HWND button = CreateWindowA(
        "BUTTON",
        text,
        WS_VISIBLE |
        WS_CHILD |
        WS_TABSTOP |
        BS_OWNERDRAW,
        x, y, width, height,
        parent,
        (HMENU)(INT_PTR)id,
        NULL,
        NULL);

    SetControlFont(button, hButtonFont);

    return button;
}

void DrawBlueButton(const DRAWITEMSTRUCT* item)
{
    HDC dc = item->hDC;
    RECT rect = item->rcItem;

    int id = (int)item->CtlID;

    COLORREF color = RGB(18, 43, 75);

    if (id == ID_ONLINE)
        color = RGB(0, 116, 235);
    else if (id == ID_OFFLINE)
        color = RGB(13, 70, 130);
    else if (id == ID_CLEAR)
        color = RGB(65, 36, 55);

    if (item->itemState & ODS_SELECTED)
    {
        color = RGB(
            GetRValue(color) * 3 / 4,
            GetGValue(color) * 3 / 4,
            GetBValue(color) * 3 / 4);
    }

    HBRUSH brush = CreateSolidBrush(color);

    HPEN pen = CreatePen(
        PS_SOLID,
        1,
        RGB(48, 139, 230));

    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);

    RoundRect(
        dc,
        rect.left + 2,
        rect.top + 2,
        rect.right - 2,
        rect.bottom - 2,
        12,
        12);

    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);

    DeleteObject(brush);
    DeleteObject(pen);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));

    HFONT oldFont = (HFONT)SelectObject(
        dc,
        hButtonFont);

    char text[128] = {};

    GetWindowTextA(
        item->hwndItem,
        text,
        sizeof(text));

    DrawTextA(
        dc,
        text,
        -1,
        &rect,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(dc, oldFont);

    if (item->itemState & ODS_FOCUS)
    {
        InflateRect(&rect, -7, -7);
        DrawFocusRect(dc, &rect);
    }
}

// --------------------------------------------------
// WINDOW PROCEDURE
// --------------------------------------------------

LRESULT CALLBACK WindowProc(
    HWND window,
    UINT message,
    WPARAM wParam,
    LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
    {
        hTitle = CreateLabel(
            window,
            "CODE GENIUS AI",
            28, 20, 540, 43,
            hTitleFont);

        CreateLabel(
            window,
            "YOUR SMART CODING WORKSPACE",
            31, 65, 450, 26,
            hNormalFont);

        CreateLabel(
            window,
            "Programming Language:",
            28, 112, 260, 25,
            hNormalFont);

        hLang = CreateWindowA(
            "COMBOBOX",
            "",
            WS_VISIBLE |
            WS_CHILD |
            WS_TABSTOP |
            CBS_DROPDOWNLIST |
            WS_VSCROLL,
            28, 139, 250, 220,
            window,
            (HMENU)ID_LANG,
            NULL,
            NULL);

        SetControlFont(hLang, hNormalFont);

        const char* languages[] =
        {
            "Python",
            "C++",
            "Java",
            "C#",
            "JavaScript",
            "HTML",
            "CSS",
            "PHP"
        };

        for (const char* language : languages)
        {
            SendMessageA(
                hLang,
                CB_ADDSTRING,
                0,
                (LPARAM)language);
        }

        SendMessageA(
            hLang,
            CB_SETCURSEL,
            0,
            0);

        CreateLabel(
            window,
            "Describe your code request:",
            28, 190, 350, 25,
            hNormalFont);

        hRequest = CreateWindowExA(
            WS_EX_CLIENTEDGE,
            "EDIT",
            "",
            WS_VISIBLE |
            WS_CHILD |
            WS_TABSTOP |
            ES_MULTILINE |
            ES_AUTOVSCROLL |
            WS_VSCROLL |
            ES_WANTRETURN,
            28, 217, 752, 78,
            window,
            (HMENU)ID_REQUEST,
            NULL,
            NULL);

        SetControlFont(hRequest, hNormalFont);

        CreateBlueButton(
            window,
            "Offline Generate",
            28, 315, 154, 43,
            ID_OFFLINE);

        hOnlineButton = CreateBlueButton(
            window,
            "Online AI",
            192, 315, 154, 43,
            ID_ONLINE);

        CreateBlueButton(
            window,
            "Copy",
            356, 315, 110, 43,
            ID_COPY);

        CreateBlueButton(
            window,
            "Save",
            476, 315, 110, 43,
            ID_SAVE);

        CreateBlueButton(
            window,
            "Clear",
            596, 315, 110, 43,
            ID_CLEAR);

        CreateLabel(
            window,
            "GENERATED CODE / AI RESPONSE",
            28, 378, 450, 25,
            hNormalFont);

        hOutput = CreateWindowExA(
            WS_EX_CLIENTEDGE,
            "EDIT",
            "",
            WS_VISIBLE |
            WS_CHILD |
            WS_TABSTOP |
            WS_VSCROLL |
            ES_MULTILINE |
            ES_AUTOVSCROLL |
            ES_READONLY,
            28, 405, 752, 260,
            window,
            (HMENU)ID_OUTPUT,
            NULL,
            NULL);

        SetControlFont(hOutput, hOutputFont);

        hStatus = CreateWindowA(
            "STATIC",
            "READY | OFFLINE TEMPLATES AVAILABLE",
            WS_VISIBLE | WS_CHILD,
            28, 681, 600, 24,
            window,
            (HMENU)ID_STATUS,
            NULL,
            NULL);

        SetControlFont(hStatus, hNormalFont);

        CreateLabel(
            window,
            "POWERED BY AYM",
            625, 681, 155, 24,
            hNormalFont);

        return 0;
    }

    case WM_CTLCOLORSTATIC:
    {
        HDC dc = (HDC)wParam;
        HWND control = (HWND)lParam;

        SetBkMode(dc, TRANSPARENT);

        if (control == hTitle)
            SetTextColor(dc, RGB(55, 157, 255));
        else
            SetTextColor(dc, RGB(190, 207, 230));

        return (LRESULT)hBackgroundBrush;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    {
        HDC dc = (HDC)wParam;

        SetTextColor(dc, RGB(222, 235, 250));
        SetBkColor(dc, RGB(10, 20, 37));

        return (LRESULT)hEditBrush;
    }

    case WM_DRAWITEM:
    {
        DRAWITEMSTRUCT* item =
            (DRAWITEMSTRUCT*)lParam;

        if (item)
        {
            DrawBlueButton(item);
            return TRUE;
        }

        break;
    }

    case WM_PAINT:
    {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(window, &paint);

        RECT rect;
        GetClientRect(window, &rect);

        RECT accent = { 0, 0, rect.right, 5 };

        FillRect(dc, &accent, hBlueBrush);

        EndPaint(window, &paint);
        return 0;
    }

    case WM_COMMAND:
    {
        switch (LOWORD(wParam))
        {
        case ID_OFFLINE:
        {
            std::string request = GetText(hRequest);

            if (request.empty())
            {
                MessageBoxA(
                    window,
                    "Enter a coding request first.",
                    "CODE GENIUS AI",
                    MB_OK | MB_ICONINFORMATION);

                return 0;
            }

            std::string result =
                OfflineGenerate(
                    SelectedLanguage(),
                    request);

            SetWindowTextA(hOutput, result.c_str());
            SetWindowTextA(hStatus, "OFFLINE TEMPLATE GENERATED");

            return 0;
        }

        case ID_ONLINE:
        {
            std::string request = GetText(hRequest);

            if (request.empty())
            {
                MessageBoxA(
                    window,
                    "Enter a coding request first.",
                    "CODE GENIUS AI",
                    MB_OK | MB_ICONINFORMATION);

                return 0;
            }

            if (g_busy.load())
                return 0;

            std::string prompt =
                "You are a helpful programming assistant. "
                "Generate or explain code for the selected language. "
                "Return code in a code block when appropriate. "
                "Language: " + SelectedLanguage() +
                ". User request: " + request;

            bool expected = false;

            if (!g_busy.compare_exchange_strong(
                expected,
                true))
            {
                return 0;
            }

            SetWindowTextA(
                hOutput,
                "Connecting to CODE GENIUS AI through Supabase...");

            SetWindowTextA(
                hStatus,
                "ONLINE | CONNECTING TO SUPABASE");

            EnableWindow(hOnlineButton, FALSE);

            try
            {
                std::thread(
                    [window, prompt]()
                    {
                        std::string result =
                            SupabaseRequest(prompt);

                        if (!g_closing.load() &&
                            IsWindow(window))
                        {
                            std::string* resultPointer =
                                new (std::nothrow)
                                std::string(std::move(result));

                            if (resultPointer)
                            {
                                if (!PostMessageA(
                                    window,
                                    WM_API_RESULT,
                                    0,
                                    (LPARAM)resultPointer))
                                {
                                    delete resultPointer;
                                }
                            }
                        }

                        g_busy.store(false);
                    }).detach();
            }
            catch (...)
            {
                g_busy.store(false);

                EnableWindow(hOnlineButton, TRUE);

                SetWindowTextA(
                    hOutput,
                    "Could not start the network worker.");

                SetWindowTextA(
                    hStatus,
                    "ONLINE REQUEST COULD NOT START");
            }

            return 0;
        }

        case ID_COPY:
            CopyCode(window);
            SetWindowTextA(hStatus, "COPY REQUEST COMPLETED");
            return 0;

        case ID_SAVE:
            SaveCode(window);
            return 0;

        case ID_CLEAR:
            SetWindowTextA(hRequest, "");
            SetWindowTextA(hOutput, "");
            SetWindowTextA(hStatus, "READY | CLEARED");
            return 0;
        }

        break;
    }

    case WM_API_RESULT:
    {
        std::unique_ptr<std::string> result(
            (std::string*)lParam);

        if (result)
            SetWindowTextA(hOutput, result->c_str());

        EnableWindow(hOnlineButton, TRUE);

        SetWindowTextA(
            hStatus,
            "ONLINE REQUEST FINISHED");

        return 0;
    }

    case WM_DESTROY:
        g_closing.store(true);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcA(
        window,
        message,
        wParam,
        lParam);
}

// --------------------------------------------------
// APPLICATION START
// --------------------------------------------------

int WINAPI WinMain(
    _In_ HINSTANCE instance,
    _In_opt_ HINSTANCE previous,
    _In_ LPSTR commandLine,
    _In_ int showCommand)
{
    hBackgroundBrush =
        CreateSolidBrush(RGB(5, 9, 20));

    hEditBrush =
        CreateSolidBrush(RGB(10, 20, 37));

    hBlueBrush =
        CreateSolidBrush(RGB(0, 120, 255));

    hTitleFont = CreateFontA(
        30, 0, 0, 0,
        FW_BOLD,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        "Segoe UI");

    hNormalFont = CreateFontA(
        16, 0, 0, 0,
        FW_NORMAL,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        "Segoe UI");

    hButtonFont = CreateFontA(
        15, 0, 0, 0,
        FW_BOLD,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        "Segoe UI");

    hOutputFont = CreateFontA(
        16, 0, 0, 0,
        FW_NORMAL,
        FALSE, FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_DONTCARE,
        "Consolas");

    WNDCLASSEXA wc = {};

    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = "CodeGeniusWindow";
    wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = hBackgroundBrush;

    // CODE GENIUS AI CUSTOM ICON
    wc.hIcon = LoadIconA(
        instance,
        MAKEINTRESOURCEA(IDI_ICON2));

    wc.hIconSm = wc.hIcon;

    if (!RegisterClassExA(&wc))
        return 0;

    HWND window = CreateWindowExA(
        0,
        "CodeGeniusWindow",
        "CODE GENIUS AI",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        820,
        760,
        NULL,
        NULL,
        instance,
        NULL);

    if (!window)
        return 0;

    ShowWindow(window, showCommand);
    UpdateWindow(window);

    MSG msg = {};

    while (GetMessageA(&msg, NULL, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    if (hTitleFont) DeleteObject(hTitleFont);
    if (hNormalFont) DeleteObject(hNormalFont);
    if (hButtonFont) DeleteObject(hButtonFont);
    if (hOutputFont) DeleteObject(hOutputFont);

    if (hBackgroundBrush) DeleteObject(hBackgroundBrush);
    if (hEditBrush) DeleteObject(hEditBrush);
    if (hBlueBrush) DeleteObject(hBlueBrush);

    return (int)msg.wParam;
}