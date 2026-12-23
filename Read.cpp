#define NOMINMAX
#include "framework.h"
#include "Resource.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <memory>
#include <fdi.h>
#include <new>
#include "HttpsApi.h"
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "cabinet.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comdlg32.lib")

namespace {
const COLORREF DayPaper = RGB(247,235,201), DayInk = RGB(65,51,35);
const COLORREF NightPaper = RGB(48,48,48), NightInk = RGB(230,230,230);
COLORREF Paper = DayPaper, Ink = DayInk, Accent = RGB(135,84,45);
const UINT DbDone = WM_APP + 1;
const UINT TrayMessage = WM_APP + 2;
constexpr WORD DefaultHotkey = 'H' | ((HOTKEYF_CONTROL | HOTKEYF_ALT) << 8);
constexpr wchar_t ReaderSettingsKey[] = L"Software\\DaiqRead";
constexpr wchar_t DisplaySettingsValue[] = L"DisplaySettings";
enum { Key=100, Login, Book0, Book1, Shelf, Chapters, Prev, Next, PrevChapter, NextChapter, Settings, AddBook, Github };
enum { TrayShow=200, TrayExit };
struct Chapter { std::wstring title; size_t start, end; };
struct Book {
    std::wstring title, file;
    int resource;
    std::wstring text;
    std::vector<Chapter> chapters;
    int chapter = 0; size_t offset = 0; bool dirty = false;
};
struct DisplaySettings {
    int brightness = 100;
    int fontSize = 22;
    int mode = 0; // 0 automatic, 1 daytime, 2 nighttime
    int dayStart = 8;
    int nightStart = 19;
};
Book books[2] = {};
struct Line { std::wstring text; size_t offset; };
struct Page { std::vector<Line> lines; size_t start; };
struct Progress { int book, chapter; size_t offset; };
struct Job { HWND window; bool save; int book; std::vector<Progress> entries; bool ok=false; bool found=false; int chapter=0; size_t offset=0; std::wstring error, url, key; };
HWND mainWindow, editKey, chapterBox;
HINSTANCE instance;
HFONT uiFont, titleFont, bodyFont;
HBRUSH paperBrush;
std::vector<HWND> controls;
std::vector<Page> pages;
std::wstring baseDir, statusText, sessionKey;
int screen=0, activeBook=0, currentPage=0, clientW=1040, clientH=760;
bool busy=false, closing=false;
int scrollY=0, dragY=0;
bool dragging=false, panning=false;
NOTIFYICONDATAW trayData{};
bool topmostEnabled = true, hiddenToTray = false, settingsOpen = false;
WORD configuredHotkey = DefaultHotkey;
int activeHotkeyId = 0;
UINT taskbarCreated = 0;
DisplaySettings displaySettings;
bool nightMode = false;
UINT_PTR displayTimer = 0;
int Scale(int x) { HDC dc=GetDC(nullptr); int dpi=GetDeviceCaps(dc,LOGPIXELSX); ReleaseDC(nullptr,dc); return MulDiv(x,dpi,96); }
int LineHeight() { return Scale(std::max(24, displaySettings.fontSize + 12)); }
DWORD WINAPI DatabaseWorker(void* ptr) {
    Job* job=static_cast<Job*>(ptr);
    try {
        std::string body;
        if(job->save){
            body="action=save&count="+std::to_string(job->entries.size());
            for(size_t i=0;i<job->entries.size();++i){const auto& p=job->entries[i];std::string suffix=std::to_string(i);
                body+="&book"+suffix+"="+std::to_string(p.book)+"&chapter"+suffix+"="+std::to_string(p.chapter)+"&offset"+suffix+"="+std::to_string(p.offset);
            }
        }else body="action=load&book="+std::to_string(job->book);
        std::string reply;
        job->ok=ApiRequest(job->url,job->key,body,reply,job->error);
        if(job->ok){
            job->ok=job->save?reply=="SAVED\n":ParseProgress(reply,job->found,job->chapter,job->offset);
            if(!job->ok)job->error=L"API 响应格式无效，进度未确认";
        }
    }catch(...){job->ok=false;job->error=L"HTTPS 同步发生异常";}
    SecureZeroMemory(job->key.data(),job->key.size()*sizeof(wchar_t));job->key.clear();
    if(!PostMessageW(job->window,DbDone,0,reinterpret_cast<LPARAM>(job)))delete job;
    return 0;
}
std::wstring Trim(const std::wstring& text) {
    size_t a=text.find_first_not_of(L" \t\r\n　\ufeff"), b=text.find_last_not_of(L" \t\r\n　");
    return a==std::wstring::npos?L"":text.substr(a,b-a+1);
}
bool IsChapter(const std::wstring& s) {
    if(s.size()<3 || s.size()>100 || s[0]!=L'第')return false;
    size_t i=1; const std::wstring digits=L"0123456789０１２３４５６７８９一二三四五六七八九十百千万零〇两";
    while(i<s.size() && digits.find(s[i])!=std::wstring::npos)++i;
    return i>1 && i<s.size() && (s[i]==L'章'||s[i]==L'节'||s[i]==L'回');
}
// Windows Cabinet/LZX decompression directly from EXE resources into memory.
// FDI is available on Windows 7; no extraction folder or extra DLL is needed.
struct CabinetState { const unsigned char* data; size_t size; std::string output; size_t expected=0; int files=0; bool closed=false; };
struct CabinetInput { CabinetState* state; size_t position=0; };
thread_local CabinetState* cabinet=nullptr;
void* DIAMONDAPI CabAlloc(ULONG size){return malloc(size);}
void DIAMONDAPI CabFree(void* ptr){free(ptr);}
INT_PTR DIAMONDAPI CabOpen(char*,int,int){auto p=new(std::nothrow) CabinetInput{cabinet};return p?reinterpret_cast<INT_PTR>(p):-1;}
UINT DIAMONDAPI CabRead(INT_PTR handle,void* out,UINT count){
    auto p=reinterpret_cast<CabinetInput*>(handle);size_t n=std::min<size_t>(count,p->state->size-p->position);
    memcpy(out,p->state->data+p->position,n);p->position+=n;return static_cast<UINT>(n);
}
UINT DIAMONDAPI CabWrite(INT_PTR handle,void* data,UINT count){
    if(handle!=2 || cabinet->output.size()>cabinet->expected || count>cabinet->expected-cabinet->output.size())return (UINT)-1;
    try{cabinet->output.append(static_cast<const char*>(data),count);return count;}catch(...){return (UINT)-1;}
}
int DIAMONDAPI CabClose(INT_PTR handle){if(handle!=2)delete reinterpret_cast<CabinetInput*>(handle);return 0;}
long DIAMONDAPI CabSeek(INT_PTR handle,long offset,int origin){
    auto p=reinterpret_cast<CabinetInput*>(handle);
    long long pos=(origin==SEEK_SET?0:origin==SEEK_CUR?static_cast<long long>(p->position):origin==SEEK_END?static_cast<long long>(p->state->size):-1);
    if(pos<0)return -1;pos+=offset;if(pos<0||pos>static_cast<long long>(p->state->size))return -1;
    p->position=static_cast<size_t>(pos);return static_cast<long>(pos);
}
INT_PTR DIAMONDAPI CabNotify(FDINOTIFICATIONTYPE type,PFDINOTIFICATION note){
    if(type==fdintCOPY_FILE){
        if(++cabinet->files!=1 || note->cb<=0 || note->cb>128*1024*1024)return -1;
        cabinet->expected=static_cast<size_t>(note->cb);
        try{cabinet->output.reserve(cabinet->expected);}catch(...){return -1;}
        return 2;
    }
    if(type==fdintCLOSE_FILE_INFO){cabinet->closed=true;return TRUE;}
    if(type==fdintNEXT_CABINET || type==fdintPARTIAL_FILE)return -1;
    return 0;
}
bool ReadEmbeddedBook(int id,std::string& raw){
    HMODULE module=GetModuleHandleW(nullptr);
    HRSRC resource=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);if(!resource)return false;
    HGLOBAL loaded=LoadResource(module,resource);if(!loaded)return false;
    CabinetState state{static_cast<const unsigned char*>(LockResource(loaded)),SizeofResource(module,resource)};
    if(!state.data||!state.size)return false;
    ERF error={};HFDI decoder=FDICreate(CabAlloc,CabFree,CabOpen,CabRead,CabWrite,CabClose,CabSeek,cpuUNKNOWN,&error);
    if(!decoder)return false;
    cabinet=&state;char name[]="book.cab",path[]="";
    BOOL ok=FDICopy(decoder,name,path,0,CabNotify,nullptr,nullptr);FDIDestroy(decoder);cabinet=nullptr;
    if(!ok||!state.closed||state.files!=1||state.output.size()!=state.expected)return false;
    raw.swap(state.output);return true;
}
bool ParseBook(Book& b, std::string& raw) {
    if(!b.chapters.empty())return true;
    if(raw.size()>=2 && (unsigned char)raw[0]==0xff && (unsigned char)raw[1]==0xfe) {
        for(size_t i=2;i+1<raw.size();i+=2)b.text.push_back(static_cast<wchar_t>((unsigned char)raw[i]|((unsigned char)raw[i+1]<<8)));
    } else {
        const char* data=raw.data(); int count=static_cast<int>(raw.size());
        if(raw.size()>=3 && raw.compare(0,3,"\xef\xbb\xbf")==0){data+=3;count-=3;}
        UINT cp=CP_UTF8; int n=MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,data,count,nullptr,0);
        if(n==0){cp=936;n=MultiByteToWideChar(cp,0,data,count,nullptr,0);}
        if(n==0)return false;
        b.text.resize(n);MultiByteToWideChar(cp,0,data,count,&b.text[0],n);
    }
    b.text.erase(std::remove(b.text.begin(),b.text.end(),L'\r'),b.text.end());
    for(size_t pos=0;pos<b.text.size();) {
        size_t end=b.text.find(L'\n',pos);if(end==std::wstring::npos)end=b.text.size();
        std::wstring line=Trim(b.text.substr(pos,end-pos));
        if(IsChapter(line)){
            if(!b.chapters.empty())b.chapters.back().end=pos;
            b.chapters.push_back({line,pos,b.text.size()});
        }
        pos=end+1;
    }
    if(b.chapters.empty())b.chapters.push_back({L"正文",0,b.text.size()});
    return true;
}
bool LoadBook(Book& b) {
    if (!b.resource && b.file.empty()) return false;
    if (!b.resource) {
        HANDLE file = CreateFileW(b.file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 128LL * 1024 * 1024) { CloseHandle(file); return false; }
        std::string raw(static_cast<size_t>(size.QuadPart), '\0'); DWORD read = 0;
        const bool ok = ReadFile(file, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr) != FALSE;
        CloseHandle(file);
        if (!ok || read != raw.size()) return false;
        return ParseBook(b, raw);
    }
    std::string raw;
    if (!ReadEmbeddedBook(b.resource, raw)) return false;
    return ParseBook(b, raw);
}
RECT ReadingRect(){return {Scale(316),Scale(151),clientW-Scale(64),clientH-Scale(105)};}
int PageY(int page){int rows=0;for(int i=0;i<page;++i)rows+=static_cast<int>(pages[i].lines.size());return rows*LineHeight();}
void SyncScroll(bool markDirty){
    if(pages.empty())return;
    int count=0;for(const auto& page:pages)count+=static_cast<int>(page.lines.size());
    scrollY=std::max(0,std::min(scrollY,std::max(0,count-1)*LineHeight()));
    int row=scrollY/LineHeight();currentPage=0;
    while(currentPage+1<(int)pages.size() && row>=(int)pages[currentPage].lines.size()){row-=static_cast<int>(pages[currentPage].lines.size());++currentPage;}
    auto& b=books[activeBook];b.offset=pages[currentPage].lines[row].offset;if(markDirty)b.dirty=true;
}
void ScrollBy(int pixels){if(screen!=2||busy||pages.empty())return;scrollY+=pixels;SyncScroll(true);InvalidateRect(mainWindow,nullptr,FALSE);}
void StopDrag(){dragging=false;panning=false;if(GetCapture()==mainWindow)ReleaseCapture();}
void Paginate() {
    if(screen!=2)return;
    Book& b=books[activeBook];const Chapter& ch=b.chapters[b.chapter];
    size_t anchor=b.offset;
    RECT area=ReadingRect();int width=std::max<int>(60,area.right-area.left), rows=std::max<int>(1,(area.bottom-area.top)/LineHeight());
    HDC dc=GetDC(mainWindow);HGDIOBJ old=SelectObject(dc,bodyFont);
    pages.clear(); Page page;page.start=0;
    size_t pos=ch.start;
    while(pos<ch.end) {
        size_t end=b.text.find(L'\n',pos);if(end==std::wstring::npos||end>ch.end)end=ch.end;
        if(pos==end){page.lines.push_back({L"",pos-ch.start});pos=end+1;}
        else {
            int fit=0;SIZE size;
            int length=static_cast<int>(std::min<size_t>(end-pos,4096));
            GetTextExtentExPointW(dc,b.text.data()+pos,length,width,&fit,nullptr,&size);fit=std::max(1,fit);
            if(fit>1 && b.text[pos+fit-1]>=0xd800 && b.text[pos+fit-1]<=0xdbff)--fit;
            page.lines.push_back({b.text.substr(pos,fit),pos-ch.start});pos+=fit;
            if(pos==end)pos=end+1;
        }
        if(static_cast<int>(page.lines.size())>=rows){pages.push_back(page);page=Page();page.start=pos-ch.start;}
    }
    if(!page.lines.empty()||pages.empty())pages.push_back(page);
    SelectObject(dc,old);ReleaseDC(mainWindow,dc);
    currentPage=0;for(size_t i=0;i<pages.size();++i)if(pages[i].start<=anchor)currentPage=static_cast<int>(i);
    scrollY=PageY(currentPage);
    for(size_t i=0;i<pages[currentPage].lines.size();++i){if(pages[currentPage].lines[i].offset<=anchor)scrollY=PageY(currentPage)+static_cast<int>(i)*LineHeight();}
    InvalidateRect(mainWindow,nullptr,TRUE);
}
HWND Control(const wchar_t* cls, const wchar_t* text,int id,DWORD style=0) {
    HWND w=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,0,0,1,1,mainWindow,(HMENU)(INT_PTR)id,instance,nullptr);
    SendMessageW(w,WM_SETFONT,(WPARAM)uiFont,TRUE);controls.push_back(w);return w;
}
void Button(const wchar_t* text,int id){Control(L"BUTTON",text,id,BS_OWNERDRAW);}
void Position(int id,int x,int y,int w,int h){MoveWindow(GetDlgItem(mainWindow,id),x,y,w,h,TRUE);}
void ApplyTopmost() {
    SetWindowPos(mainWindow, topmostEnabled ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool RegisterReaderHotkey(WORD shortcut) {
    const UINT key = LOBYTE(shortcut);
    const BYTE flags = HIBYTE(shortcut);
    UINT modifiers = MOD_NOREPEAT;
    if (flags & HOTKEYF_CONTROL) modifiers |= MOD_CONTROL;
    if (flags & HOTKEYF_ALT) modifiers |= MOD_ALT;
    if (flags & HOTKEYF_SHIFT) modifiers |= MOD_SHIFT;
    if (!key || modifiers == MOD_NOREPEAT) return false;
    if (activeHotkeyId && shortcut == configuredHotkey) return true;

    // Keep the current shortcut active if the requested combination is unavailable.
    const int newId = activeHotkeyId == 1 ? 2 : 1;
    if (!RegisterHotKey(mainWindow, newId, modifiers, key)) return false;
    if (activeHotkeyId) UnregisterHotKey(mainWindow, activeHotkeyId);
    activeHotkeyId = newId;
    configuredHotkey = shortcut;
    return true;
}

bool AddTrayIcon() {
    trayData.cbSize = sizeof(trayData);
    trayData.hWnd = mainWindow;
    trayData.uID = 1;
    trayData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    trayData.uCallbackMessage = TrayMessage;
    trayData.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_SMALL));
    lstrcpynW(trayData.szTip, L"DaiqRead", ARRAYSIZE(trayData.szTip));
    return Shell_NotifyIconW(NIM_ADD, &trayData) != FALSE;
}

void ShowFromTray() {
    if (hiddenToTray) Shell_NotifyIconW(NIM_DELETE, &trayData);
    hiddenToTray = false;
    ShowWindow(mainWindow, IsIconic(mainWindow) ? SW_RESTORE : SW_SHOW);
    ApplyTopmost();
    SetForegroundWindow(mainWindow);
}

void ToggleReaderWindow() {
    if (hiddenToTray || IsIconic(mainWindow)) {
        ShowFromTray();
    } else if (AddTrayIcon()) {
        StopDrag();
        hiddenToTray = true;
        ShowWindow(mainWindow, SW_HIDE);
    } else {
        MessageBoxW(mainWindow, L"无法添加通知区域图标，窗口保持显示。",
                    L"DaiqRead", MB_OK | MB_ICONWARNING);
    }
}

void ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, TrayShow, L"显示窗口");
    AppendMenuW(menu, MF_STRING, TrayExit, L"退出");
    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(mainWindow);
    const UINT choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                       cursor.x, cursor.y, 0, mainWindow, nullptr);
    DestroyMenu(menu);
    PostMessageW(mainWindow, WM_NULL, 0, 0);
    if (choice == TrayShow) ShowFromTray();
    if (choice == TrayExit) PostMessageW(mainWindow, WM_CLOSE, 0, 0);
}

bool IsNightHour(int hour, const DisplaySettings& settings) {
    if (settings.dayStart < settings.nightStart)
        return hour < settings.dayStart || hour >= settings.nightStart;
    return hour >= settings.nightStart && hour < settings.dayStart;
}

bool UseNightMode() {
    SYSTEMTIME localTime{};
    GetLocalTime(&localTime);
    return displaySettings.mode == 2 ||
        (displaySettings.mode == 0 && IsNightHour(localTime.wHour, displaySettings));
}

COLORREF DisplayColor(COLORREF color) {
    auto adjust = [](BYTE channel) {
        return std::min(255, (static_cast<int>(channel) * displaySettings.brightness + 50) / 100);
    };
    return RGB(adjust(GetRValue(color)), adjust(GetGValue(color)), adjust(GetBValue(color)));
}

bool SaveDisplaySettings() {
    return RegSetKeyValueW(HKEY_CURRENT_USER, ReaderSettingsKey, DisplaySettingsValue,
                           REG_BINARY, &displaySettings, sizeof(displaySettings)) == ERROR_SUCCESS;
}

void ApplyDisplaySettings(bool repaginate) {
    nightMode = UseNightMode();
    Paper = DisplayColor(nightMode ? NightPaper : DayPaper);
    Ink = DisplayColor(nightMode ? NightInk : DayInk);
    Accent = nightMode ? RGB(210,165,110) : RGB(135,84,45);

    if (paperBrush) DeleteObject(paperBrush);
    paperBrush = CreateSolidBrush(Paper);
    if (uiFont) DeleteObject(uiFont);
    if (titleFont) DeleteObject(titleFont);
    if (bodyFont) DeleteObject(bodyFont);
    uiFont = CreateFontW(-Scale(17),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                         OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei");
    titleFont = CreateFontW(-Scale(32),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei");
    bodyFont = CreateFontW(-Scale(displaySettings.fontSize),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"SimSun");
    for (HWND control : controls) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
    if (repaginate && screen == 2) Paginate();
    InvalidateRect(mainWindow, nullptr, TRUE);
}

INT_PTR CALLBACK SettingsProc(HWND dialog, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_CTLCOLORDLG || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX) {
        SetTextColor(reinterpret_cast<HDC>(wp), Ink);
        SetBkColor(reinterpret_cast<HDC>(wp), Paper);
        return reinterpret_cast<INT_PTR>(paperBrush);
    }
    if (message == WM_INITDIALOG) {
        SendDlgItemMessageW(dialog, IDC_READER_HOTKEY, HKM_SETHOTKEY, configuredHotkey, 0);
        CheckDlgButton(dialog, IDC_READER_TOPMOST, topmostEnabled ? BST_CHECKED : BST_UNCHECKED);
        SendDlgItemMessageW(dialog, IDC_BRIGHTNESS, TBM_SETRANGE, TRUE, MAKELONG(40,140));
        SendDlgItemMessageW(dialog, IDC_BRIGHTNESS, TBM_SETPOS, TRUE, displaySettings.brightness);
        SetDlgItemInt(dialog, IDC_BRIGHTNESS_VALUE, displaySettings.brightness, FALSE);
        SendDlgItemMessageW(dialog, IDC_FONT_SIZE_SPIN, UDM_SETBUDDY, reinterpret_cast<WPARAM>(GetDlgItem(dialog, IDC_FONT_SIZE)), 0);
        SendDlgItemMessageW(dialog, IDC_FONT_SIZE_SPIN, UDM_SETRANGE32, 14, 36);
        SetDlgItemInt(dialog, IDC_FONT_SIZE, displaySettings.fontSize, FALSE);
        SendDlgItemMessageW(dialog, IDC_DISPLAY_MODE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"自动（按本地时间）"));
        SendDlgItemMessageW(dialog, IDC_DISPLAY_MODE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"白日"));
        SendDlgItemMessageW(dialog, IDC_DISPLAY_MODE, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"夜间"));
        SendDlgItemMessageW(dialog, IDC_DISPLAY_MODE, CB_SETCURSEL, displaySettings.mode, 0);
        for (int hour = 0; hour < 24; ++hour) {
            wchar_t label[8];
            swprintf_s(label, L"%02d:00", hour);
            SendDlgItemMessageW(dialog, IDC_DAY_START, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
            SendDlgItemMessageW(dialog, IDC_NIGHT_START, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        }
        SendDlgItemMessageW(dialog, IDC_DAY_START, CB_SETCURSEL, displaySettings.dayStart, 0);
        SendDlgItemMessageW(dialog, IDC_NIGHT_START, CB_SETCURSEL, displaySettings.nightStart, 0);
        return TRUE;
    }
    if (message == WM_HSCROLL && reinterpret_cast<HWND>(lp) == GetDlgItem(dialog, IDC_BRIGHTNESS)) {
        const int value = static_cast<int>(SendDlgItemMessageW(dialog, IDC_BRIGHTNESS, TBM_GETPOS, 0, 0));
        SetDlgItemInt(dialog, IDC_BRIGHTNESS_VALUE, value, FALSE);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    if (LOWORD(wp) == IDCANCEL) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (LOWORD(wp) != IDOK) return FALSE;

    DisplaySettings nextSettings;
    BOOL numericValueValid = FALSE;
    nextSettings.fontSize = static_cast<int>(GetDlgItemInt(dialog, IDC_FONT_SIZE, &numericValueValid, FALSE));
    if (!numericValueValid || nextSettings.fontSize < 14 || nextSettings.fontSize > 36) {
        MessageBoxW(dialog, L"字号范围为 14 到 36。", L"DaiqRead 设置", MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    nextSettings.brightness = static_cast<int>(SendDlgItemMessageW(dialog, IDC_BRIGHTNESS, TBM_GETPOS, 0, 0));
    nextSettings.mode = static_cast<int>(SendDlgItemMessageW(dialog, IDC_DISPLAY_MODE, CB_GETCURSEL, 0, 0));
    nextSettings.dayStart = static_cast<int>(SendDlgItemMessageW(dialog, IDC_DAY_START, CB_GETCURSEL, 0, 0));
    nextSettings.nightStart = static_cast<int>(SendDlgItemMessageW(dialog, IDC_NIGHT_START, CB_GETCURSEL, 0, 0));
    if (nextSettings.dayStart == nextSettings.nightStart) {
        MessageBoxW(dialog, L"白日和夜间的开始时间需要不同。", L"DaiqRead 设置", MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    const WORD shortcut = static_cast<WORD>(
        SendDlgItemMessageW(dialog, IDC_READER_HOTKEY, HKM_GETHOTKEY, 0, 0));
    if (!LOBYTE(shortcut) || !(HIBYTE(shortcut) & (HOTKEYF_CONTROL | HOTKEYF_ALT | HOTKEYF_SHIFT))) {
        MessageBoxW(dialog, L"请按下带 Ctrl、Alt 或 Shift 的组合键。",
                    L"DaiqRead 设置", MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    if (!RegisterReaderHotkey(shortcut)) {
        MessageBoxW(dialog, L"这个快捷键被占用或由系统保留，请换一个组合键。",
                    L"DaiqRead 设置", MB_OK | MB_ICONWARNING);
        return TRUE;
    }

    topmostEnabled = IsDlgButtonChecked(dialog, IDC_READER_TOPMOST) == BST_CHECKED;
    ApplyTopmost();
    const DWORD savedSettings = MAKELONG(configuredHotkey, topmostEnabled ? 1 : 0);
    const bool savedWindowSettings = RegSetKeyValueW(HKEY_CURRENT_USER, ReaderSettingsKey, L"WindowSettings",
                                                     REG_DWORD, &savedSettings, sizeof(savedSettings)) == ERROR_SUCCESS;
    displaySettings = nextSettings;
    const bool savedDisplaySettings = SaveDisplaySettings();
    ApplyDisplaySettings(true);
    if (!savedWindowSettings || !savedDisplaySettings) {
        MessageBoxW(dialog, L"设置已生效，但无法保存到下次启动。",
                    L"DaiqRead 设置", MB_OK | MB_ICONWARNING);
    }
    EndDialog(dialog, IDOK);
    return TRUE;
}

void ShowSettings() {
    settingsOpen = true;
    const INT_PTR result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_READER_SETTINGS),
                                           mainWindow, SettingsProc, 0);
    settingsOpen = false;
    if (result == -1) {
        MessageBoxW(mainWindow, L"无法打开设置窗口。", L"DaiqRead", MB_OK | MB_ICONWARNING);
    }
}

void Layout() {
    int cx=clientW/2;
    if (screen != 0) Position(Settings, clientW-Scale(70), Scale(30), Scale(42), Scale(40));
    if(screen==0){Position(Key,cx-Scale(190),Scale(285),Scale(380),Scale(42));Position(Login,cx-Scale(190),Scale(350),Scale(380),Scale(48));}
    if(screen==1){Position(Book0,cx-Scale(330),Scale(245),Scale(310),Scale(230));Position(Book1,cx+Scale(20),Scale(245),Scale(310),Scale(230));Position(AddBook,cx-Scale(330),Scale(505),Scale(310),Scale(50));Position(Github,cx+Scale(20),Scale(505),Scale(310),Scale(50));}
    if(screen==2){
        Position(Shelf,Scale(28),Scale(30),Scale(180),Scale(40));
        Position(Chapters,Scale(24),Scale(144),Scale(248),clientH-Scale(210));
        Position(PrevChapter,Scale(316),clientH-Scale(72),Scale(110),Scale(40));
        Position(Prev,Scale(438),clientH-Scale(72),Scale(110),Scale(40));
        Position(Next,clientW-Scale(308),clientH-Scale(72),Scale(110),Scale(40));
        Position(NextChapter,clientW-Scale(186),clientH-Scale(72),Scale(122),Scale(40));
        Paginate();
    }
}
void SetScreen(int next) {
    StopDrag();
    for(HWND w:controls)DestroyWindow(w);controls.clear();editKey=nullptr;chapterBox=nullptr;screen=next;
    if(screen==1){
        Button(books[0].file.empty() ? L"尚未添加书本" : books[0].title.c_str(),Book0);
        Button(books[1].file.empty() ? L"尚未添加书本" : books[1].title.c_str(),Book1);
        Button(L"＋ 添加 TXT 书本",AddBook); Button(L"◉ GitHub  ↗",Github);
    }
    if(screen==2){
        Button(L"← 返回书架",Shelf);
        chapterBox=Control(L"LISTBOX",L"",Chapters,LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL);
        SendMessageW(chapterBox,WM_SETREDRAW,FALSE,0);
        for(const auto& ch:books[activeBook].chapters)SendMessageW(chapterBox,LB_ADDSTRING,0,(LPARAM)ch.title.c_str());
        SendMessageW(chapterBox,LB_SETCURSEL,books[activeBook].chapter,0);SendMessageW(chapterBox,WM_SETREDRAW,TRUE,0);
        Button(L"上一章",PrevChapter);Button(L"← 上一页",Prev);Button(L"下一页 →",Next);Button(L"下一章",NextChapter);
    }
    if (screen != 0) Button(L"设置", Settings);
    Layout();InvalidateRect(mainWindow,nullptr,TRUE);
}
void StartJob(bool save,int book) {
    StopDrag();
    auto job=std::make_unique<Job>();job->window=mainWindow;job->save=save;job->book=book;job->url=L"https://daiq.top:40100/reader/progress.php";job->key=sessionKey;
    if(save)for(int i=0;i<2;++i)if(books[i].dirty)job->entries.push_back({i,books[i].chapter,books[i].offset});
    busy=true;for(HWND w:controls)EnableWindow(w,FALSE);
    statusText=save?L"正在保存阅读进度，请稍候…":L"正在读取服务器进度…";InvalidateRect(mainWindow,nullptr,TRUE);
    HANDLE thread=CreateThread(nullptr,0,DatabaseWorker,job.get(),0,nullptr);
    if(thread){CloseHandle(thread);job.release();}
    else {job->error=L"无法启动同步任务";PostMessageW(mainWindow,DbDone,0,(LPARAM)job.release());}
}
void OpenBook(int index) {
    activeBook=index;
    if(!LoadBook(books[index])){MessageBoxW(mainWindow,L"无法读取内置书籍，EXE 资源可能损坏，请重新复制完整程序。",L"打开失败",MB_ICONERROR);return;}
    if(books[index].dirty){statusText=L"继续本次阅读";SetScreen(2);}else StartJob(false,index);
}
void AddBookFromFile() {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = mainWindow;
    dialog.lpstrFilter = L"TXT 文本文件\0*.txt\0所有文件\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = ARRAYSIZE(path);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&dialog)) return;
    int slot = books[0].file.empty() ? 0 : books[1].file.empty() ? 1 : -1;
    if (slot < 0) { MessageBoxW(mainWindow, L"书架最多保留两本书，请先重启软件重新选择。", L"添加书本", MB_ICONINFORMATION); return; }
    books[slot] = {};
    books[slot].file = path;
    const wchar_t* name = wcsrchr(path, L'\\');
    books[slot].title = name ? name + 1 : path;
    const size_t extension = books[slot].title.rfind(L".txt");
    if (extension != std::wstring::npos) books[slot].title.resize(extension);
    SetScreen(1);
}
void ChangeChapter(int chapter) {
    Book& b=books[activeBook]; if(chapter<0||chapter>=static_cast<int>(b.chapters.size()))return;
    b.chapter=chapter;b.offset=0;b.dirty=true;SendMessageW(chapterBox,LB_SETCURSEL,chapter,0);Paginate();
}
void Flip(int delta) {
    if(busy||screen!=2)return;
    Book& b=books[activeBook];int next=currentPage+delta;
    if(next<0){if(b.chapter==0)return;ChangeChapter(b.chapter-1);currentPage=static_cast<int>(pages.size())-1;}
    else if(next>=static_cast<int>(pages.size())){if(b.chapter+1>=static_cast<int>(b.chapters.size()))return;ChangeChapter(b.chapter+1);}
    else currentPage=next;
    b.offset=pages[currentPage].start;b.dirty=true;InvalidateRect(mainWindow,nullptr,TRUE);
    scrollY=PageY(currentPage);
}
void Text(HDC dc,const std::wstring& s,RECT r,HFONT font,UINT flags=DT_LEFT|DT_TOP|DT_NOPREFIX){SelectObject(dc,font);SetTextColor(dc,Ink);SetBkMode(dc,TRANSPARENT);DrawTextW(dc,s.c_str(),-1,&r,flags);}
void DrawSettingsIcon(HDC dc, const RECT& bounds, COLORREF background) {
    const int x = (bounds.left + bounds.right) / 2;
    const int y = (bounds.top + bounds.bottom) / 2;
    const int outer = Scale(11), diagonal = Scale(8), inner = Scale(4);
    const POINT teeth[] = {{outer,0}, {-outer,0}, {0,outer}, {0,-outer},
                           {diagonal,diagonal}, {diagonal,-diagonal},
                           {-diagonal,diagonal}, {-diagonal,-diagonal}};
    HPEN pen = CreatePen(PS_SOLID, Scale(3), Ink);
    const int saved = SaveDC(dc);
    SelectObject(dc, pen);
    for (const POINT& tooth : teeth) {
        MoveToEx(dc, x, y, nullptr);
        LineTo(dc, x + tooth.x, y + tooth.y);
    }
    SelectObject(dc, GetStockObject(NULL_PEN));
    SelectObject(dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, Ink);
    Ellipse(dc, x-diagonal, y-diagonal, x+diagonal+1, y+diagonal+1);
    SetDCBrushColor(dc, background);
    Ellipse(dc, x-inner, y-inner, x+inner+1, y+inner+1);
    RestoreDC(dc, saved);
    DeleteObject(pen);
}
void Paint(HDC dc) {
    RECT full={0,0,clientW,clientH};FillRect(dc,&full,paperBrush);
    if(screen<2) {

        Text(dc,L"DaiqRead",{0,Scale(127),clientW,Scale(185)},titleFont,DT_CENTER|DT_NOPREFIX);
        Text(dc,L"选择本地 TXT 书本，或前往 GitHub 项目页",{0,Scale(192),clientW,Scale(230)},uiFont,DT_CENTER|DT_NOPREFIX);
    } else {
        const Book& b=books[activeBook];
        Text(dc,b.title,{Scale(316),Scale(28),clientW-Scale(85),Scale(75)},titleFont);
        Text(dc,L"章节目录 · "+std::to_wstring(b.chapters.size())+L" 章",{Scale(28),Scale(100),Scale(270),Scale(135)},uiFont);
        Text(dc,b.chapters[b.chapter].title,{Scale(316),Scale(94),clientW-Scale(55),Scale(130)},uiFont,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        RECT area=ReadingRect();int y=area.top-scrollY;
        int saved=SaveDC(dc);IntersectClipRect(dc,area.left,area.top,area.right,area.bottom);
        const int lineHeight = LineHeight();
        for(const auto& page:pages)for(const auto& line:page.lines){if(y+lineHeight>area.top&&y<area.bottom)Text(dc,line.text,{area.left,y,area.right,y+lineHeight},bodyFont,DT_SINGLELINE|DT_NOPREFIX);y+=lineHeight;}
        RestoreDC(dc,saved);
        Text(dc,std::to_wstring(currentPage+1)+L" / "+std::to_wstring(pages.size()),{Scale(550),clientH-Scale(65),clientW-Scale(315),clientH-Scale(30)},uiFont,DT_CENTER|DT_SINGLELINE|DT_NOPREFIX);
    }
    Text(dc,statusText,{Scale(28),clientH-Scale(27),clientW-Scale(28),clientH},uiFont,DT_LEFT|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
}
LRESULT CALLBACK WindowProc(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    if (taskbarCreated && msg == taskbarCreated) {
        if (hiddenToTray && !AddTrayIcon()) ShowFromTray();
        return 0;
    }
    switch(msg) {
    case WM_HOTKEY:
        if (activeHotkeyId && static_cast<int>(wp) == activeHotkeyId && !settingsOpen && !closing && IsWindowEnabled(w)) {
            ToggleReaderWindow();
        }
        return 0;
    case WM_TIMER:
        if (wp == 1 && nightMode != UseNightMode()) ApplyDisplaySettings(false);
        return 0;
    case WM_TIMECHANGE:
        if (nightMode != UseNightMode()) ApplyDisplaySettings(false);
        return 0;
    case TrayMessage:
        if (hiddenToTray && wp == trayData.uID) {
            if (lp == WM_LBUTTONUP || lp == WM_LBUTTONDBLCLK) ShowFromTray();
            if (lp == WM_RBUTTONUP) ShowTrayMenu();
        }
        return 0;
    case WM_CREATE:{mainWindow=w;GESTURECONFIG gc={GID_PAN,GC_PAN|GC_PAN_WITH_SINGLE_FINGER_VERTICALLY,GC_PAN_WITH_SINGLE_FINGER_HORIZONTALLY|GC_PAN_WITH_INERTIA};SetGestureConfig(w,0,1,&gc,sizeof(gc));ApplyDisplaySettings(false);displayTimer=SetTimer(w,1,60000,nullptr);SetScreen(1);return 0;}
    case WM_GETMINMAXINFO:((MINMAXINFO*)lp)->ptMinTrackSize={Scale(1000),Scale(700)};return 0;
    case WM_SIZE:clientW=LOWORD(lp);clientH=HIWORD(lp);if(wp!=SIZE_MINIMIZED)Layout();return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);HDC mem=CreateCompatibleDC(dc);HBITMAP bm=CreateCompatibleBitmap(dc,std::max(1,clientW),std::max(1,clientH));auto old=SelectObject(mem,bm);Paint(mem);BitBlt(dc,0,0,clientW,clientH,mem,0,0,SRCCOPY);SelectObject(mem,old);DeleteObject(bm);DeleteDC(mem);EndPaint(w,&ps);return 0;}
    case WM_CTLCOLORLISTBOX:case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:SetTextColor((HDC)wp,Ink);SetBkColor((HDC)wp,Paper);return (LRESULT)paperBrush;
    case WM_DRAWITEM:{
        auto d = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        const bool pressed = (d->itemState & ODS_SELECTED) != 0;
        const COLORREF background = DisplayColor(nightMode
            ? (pressed ? RGB(65,65,65) : RGB(35,35,35))
            : (pressed ? RGB(216,192,144) : RGB(235,214,168)));
        HBRUSH brush = CreateSolidBrush(background);
        FillRect(d->hDC, &d->rcItem, brush);
        DeleteObject(brush);
        if (d->CtlID == Settings) {
            DrawSettingsIcon(d->hDC, d->rcItem, background);
        } else {
            wchar_t label[256];
            GetWindowTextW(d->hwndItem, label, ARRAYSIZE(label));
            RECT r = d->rcItem;
            InflateRect(&r, -Scale(14), -Scale(10));
            if (d->CtlID == Book0 || d->CtlID == Book1) {
                r.top += Scale(28);
                Text(d->hDC, label, r, uiFont, DT_CENTER | DT_NOPREFIX);
            } else {
                Text(d->hDC, label, r, uiFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
        if (d->itemState & ODS_FOCUS) {
            RECT focus = d->rcItem;
            InflateRect(&focus, -4, -4);
            DrawFocusRect(d->hDC, &focus);
        }
        return TRUE;
    }
    case WM_COMMAND:if(busy)return 0;switch(LOWORD(wp)) {
        case Login:SetScreen(1);break;
        case Settings:if (screen != 0 && !settingsOpen) ShowSettings();break;
        case Book0:if(!books[0].file.empty())OpenBook(0);break;case Book1:if(!books[1].file.empty())OpenBook(1);break;case Shelf:SetScreen(1);break;
        case AddBook:AddBookFromFile();break;
        case Github:ShellExecuteW(mainWindow,L"open",L"https://github.com/LovelyDaiq/DaiqRead",nullptr,nullptr,SW_SHOWNORMAL);break;
        case Prev:Flip(-1);break;case Next:Flip(1);break;
        case PrevChapter:ChangeChapter(books[activeBook].chapter-1);break;case NextChapter:ChangeChapter(books[activeBook].chapter+1);break;
        case Chapters:if(HIWORD(wp)==LBN_SELCHANGE)ChangeChapter((int)SendMessageW(chapterBox,LB_GETCURSEL,0,0));break;
        }return 0;
    case WM_LBUTTONDOWN:{POINT pt={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};RECT r=ReadingRect();if(screen==2&&!busy&&PtInRect(&r,pt)){dragging=true;dragY=pt.y;SetCapture(w);}return 0;}
    case WM_MOUSEMOVE:if(dragging&&(wp&MK_LBUTTON)){int y=GET_Y_LPARAM(lp);ScrollBy(dragY-y);dragY=y;}return 0;
    case WM_LBUTTONUP:case WM_CANCELMODE:StopDrag();return 0;
    case WM_CAPTURECHANGED:dragging=false;return 0;
    case WM_GESTURE:{GESTUREINFO gi={sizeof(gi)};if(!GetGestureInfo((HGESTUREINFO)lp,&gi))break;
        if(gi.dwID==GID_PAN){POINT pt={gi.ptsLocation.x,gi.ptsLocation.y};ScreenToClient(w,&pt);RECT r=ReadingRect();
            if(gi.dwFlags&GF_BEGIN){panning=screen==2&&!busy&&PtInRect(&r,pt);dragging=false;dragY=pt.y;}
            else if(panning){ScrollBy(dragY-pt.y);dragY=pt.y;}
            if(gi.dwFlags&GF_END)panning=false;
            CloseGestureInfoHandle((HGESTUREINFO)lp);return 0;
        }break;}
    case WM_MOUSEWHEEL:if(screen==2 && !busy)ScrollBy(-GET_WHEEL_DELTA_WPARAM(wp)*Scale(102)/WHEEL_DELTA);return 0;
    case DbDone:{std::unique_ptr<Job> job((Job*)lp);busy=false;for(HWND control:controls)EnableWindow(control,TRUE);
        if(job->save){
            if(!job->ok){
                if (hiddenToTray) ShowFromTray();
                MessageBoxW(w,(L"无法保存进度\n\n"+job->error+L"\n请检查网络和服务器 HTTPS API。此次进度未确认保存到服务器。").c_str(),L"无法保存进度",MB_OK|MB_ICONWARNING);
            }
            DestroyWindow(w);return 0;
        }
        Book& b=books[job->book];
        if(job->ok && job->found && job->chapter<(int)b.chapters.size()){b.chapter=job->chapter;b.offset=std::min(job->offset,b.chapters[b.chapter].end-b.chapters[b.chapter].start-1);statusText=L"已恢复服务器阅读进度";}
        else if(!job->ok){
            statusText=L"无法读取服务器进度；本次从第一章开始";
            if (!hiddenToTray) MessageBoxW(w,(statusText+L"\n"+job->error).c_str(),L"云端进度不可用",MB_ICONWARNING);
        }
        else statusText=job->found?L"书籍章节已变化，从第一章开始":L"尚无云端进度，从第一章开始";
        b.dirty=true;SetScreen(2);return 0;}
    case WM_CLOSE:if(busy){
        if (hiddenToTray) ShowFromTray();
        MessageBoxW(w,L"正在连接服务器，请等待当前操作结束后再关闭。",L"请稍候",MB_ICONINFORMATION);return 0;
    }if(books[0].dirty||books[1].dirty){closing=true;StartJob(true,activeBook);}else DestroyWindow(w);return 0;
    case WM_DESTROY:
        if (displayTimer) KillTimer(w, displayTimer);
        if (activeHotkeyId) UnregisterHotKey(w, activeHotkeyId);
        if (hiddenToTray) Shell_NotifyIconW(NIM_DELETE, &trayData);
        SecureZeroMemory(sessionKey.data(),sessionKey.size()*sizeof(wchar_t));
        sessionKey.clear();
        PostQuitMessage(0);
        return 0;
    }return DefWindowProcW(w,msg,wp,lp);
}
}
int APIENTRY wWinMain(HINSTANCE h,HINSTANCE,LPWSTR,int show) {
    instance=h;SetProcessDPIAware();
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    INITCOMMONCONTROLSEX commonControls = {sizeof(commonControls), ICC_HOTKEY_CLASS | ICC_BAR_CLASSES | ICC_UPDOWN_CLASS};
    InitCommonControlsEx(&commonControls);
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    DWORD savedSettings = 0, settingsSize = sizeof(savedSettings);
    if (RegGetValueW(HKEY_CURRENT_USER, ReaderSettingsKey, L"WindowSettings", RRF_RT_REG_DWORD,
                     nullptr, &savedSettings, &settingsSize) == ERROR_SUCCESS) {
        configuredHotkey = LOWORD(savedSettings);
        topmostEnabled = HIWORD(savedSettings) != 0;
    }
    DisplaySettings loadedDisplaySettings;
    DWORD displaySettingsSize = sizeof(loadedDisplaySettings);
    if (RegGetValueW(HKEY_CURRENT_USER, ReaderSettingsKey, DisplaySettingsValue, RRF_RT_REG_BINARY,
                     nullptr, &loadedDisplaySettings, &displaySettingsSize) == ERROR_SUCCESS &&
        displaySettingsSize == sizeof(loadedDisplaySettings)) {
        displaySettings = loadedDisplaySettings;
        displaySettings.brightness = std::max(40, std::min(displaySettings.brightness, 140));
        displaySettings.fontSize = std::max(14, std::min(displaySettings.fontSize, 36));
        displaySettings.mode = std::max(0, std::min(displaySettings.mode, 2));
        displaySettings.dayStart = std::max(0, std::min(displaySettings.dayStart, 23));
        displaySettings.nightStart = std::max(0, std::min(displaySettings.nightStart, 23));
        if (displaySettings.dayStart == displaySettings.nightStart) {
            displaySettings.dayStart = 8;
            displaySettings.nightStart = 19;
        }
    }
    wchar_t path[MAX_PATH];GetModuleFileNameW(nullptr,path,MAX_PATH);baseDir=path;baseDir=baseDir.substr(0,baseDir.find_last_of(L"\\/")+1);
    paperBrush=CreateSolidBrush(Paper);
    WNDCLASSEXW cls={sizeof(cls)};cls.lpfnWndProc=WindowProc;cls.hInstance=h;cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hIcon=LoadIconW(h,MAKEINTRESOURCEW(IDI_READ));cls.lpszClassName=L"DaiqReadingRoom";RegisterClassExW(&cls);
    HWND w=CreateWindowExW(topmostEnabled ? WS_EX_TOPMOST : 0,cls.lpszClassName,L"DaiqRead",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,Scale(1100),Scale(800),nullptr,nullptr,h,nullptr);
    if(!w)return 1;ShowWindow(w,show);UpdateWindow(w);MSG msg;
    while(GetMessageW(&msg,nullptr,0,0)>0){
        if(msg.message==WM_KEYDOWN&&!busy){if(screen==0&&msg.wParam==VK_RETURN){SendMessageW(w,WM_COMMAND,Login,0);continue;}if(screen==2&&(msg.wParam==VK_PRIOR||msg.wParam==VK_NEXT)){Flip(msg.wParam==VK_PRIOR?-1:1);continue;}}
        if(!IsDialogMessageW(w,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
    DeleteObject(uiFont);DeleteObject(titleFont);DeleteObject(bodyFont);DeleteObject(paperBrush);return (int)msg.wParam;
}



