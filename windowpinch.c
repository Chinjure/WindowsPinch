/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 * WindowPinch — Standalone 5-finger pinch-to-zoom for Windows
 *
 * Extracted from AltSnap (https://github.com/RamonUnch/AltSnap)
 * Copyright (C) 2024 Raymond Gillibert (AltSnap)
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */

/* ========================================================================
 * SECTION 1: Includes and Macros
 * ======================================================================== */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include <hidusage.h>

/* HID digitizer usage defines (not all SDKs have them) */
#ifndef HID_USAGE_PAGE_DIGITIZER
#define HID_USAGE_PAGE_DIGITIZER   ((USAGE)0x0D)
#endif
#ifndef HID_USAGE_DIGITIZER_CONTACTCOUNT
#define HID_USAGE_DIGITIZER_CONTACTCOUNT ((USAGE)0x54)
#endif
#ifndef HID_USAGE_GENERIC_X
#define HID_USAGE_GENERIC_X ((USAGE)0x30)
#endif
#ifndef HID_USAGE_GENERIC_Y
#define HID_USAGE_GENERIC_Y ((USAGE)0x31)
#endif

/* Raw Input constants */
#ifndef RIDEV_INPUTSINK
#define RIDEV_INPUTSINK  0x00000100
#endif
#ifndef RIDEV_REMOVE
#define RIDEV_REMOVE      0x00000001
#endif
#ifndef RID_INPUT
#define RID_INPUT         0x10000003
#endif
#ifndef RIM_TYPEHID
#define RIM_TYPEHID       2
#endif
#ifndef RIDI_PREPARSEDDATA
#define RIDI_PREPARSEDDATA 0x20000005
#endif

/* HIDPI types — defined manually to avoid MinGW hidpi.h conflicts */
#ifndef HidP_Input
#define HidP_Input 0
#endif

typedef LONG NTSTATUS;
#define NTAPI __stdcall

typedef struct _HIDP_PREPARSED_DATA { BYTE _; } HIDP_PREPARSED_DATA;
typedef HIDP_PREPARSED_DATA *PHIDP_PREPARSED_DATA;

typedef struct _HIDP_CAPS {
    USAGE Usage, UsagePage;
    USHORT InputReportByteLength, OutputReportByteLength, FeatureReportByteLength;
    USHORT Reserved[17];
    USHORT NumberLinkCollectionNodes, NumberInputButtonCaps,
           NumberInputValueCaps, NumberInputDataIndices,
           NumberOutputButtonCaps, NumberOutputValueCaps,
           NumberOutputDataIndices, NumberFeatureButtonCaps,
           NumberFeatureValueCaps, NumberFeatureDataIndices;
} HIDP_CAPS;

typedef struct _HIDP_LINK_COLLECTION_NODE {
    USAGE LinkUsage, LinkUsagePage;
    USHORT Parent, NumberOfChildren, NextSibling, FirstChild;
    ULONG CollectionType:8, IsAlias:1, Reserved:23;
    PVOID UserContext;
} HIDP_LINK_COLLECTION_NODE;

typedef enum _HIDP_REPORT_TYPE { HidP_Input_rt, HidP_Output, HidP_Feature } HIDP_REPORT_TYPE;

/* Helper macros */
#define ARR_SZ(a)    (sizeof(a)/sizeof(*(a)))
#define CLAMP(a,x,b) ((x)<(a)?(a):((x)>(b)?(b):(x)))
#define mem00(d,n)   memset((d), 0, (n))

#ifndef GA_ROOT
#define GA_ROOT 2
#endif

/* SMTO_ABORTIFHUNG fallback */
#ifndef SMTO_ABORTIFHUNG
#define SMTO_ABORTIFHUNG 0x0002
#endif

/* ========================================================================
 * SECTION 2: Enums, Types, and Global State
 * ======================================================================== */

enum resizeX { RZ_XNONE=0, RZ_LEFT=1, RZ_RIGHT=2, RZ_XCENTER=3 };
enum resizeY { RZ_YNONE=0, RZ_TOP=1,  RZ_BOTTOM=2, RZ_YCENTER=3 };

typedef struct { BYTE x; BYTE y; } resizexy_t;
typedef struct { POINT Min; POINT Max; } rgMMI_t;

static struct {
    rgMMI_t    mmi;
    POINT      prevpt;
    POINT      offset;
    resizexy_t resize;
    RECT       origin;
    HWND       hwnd;
    UCHAR      snap;
    UCHAR      shift;
} g_state;

static struct {
    UCHAR active, five_frame_ctr, registered;
    POINT init_pt;
    HWND  init_hwnd;
    LONG  five_x[5], five_y[5], five_y_start[5], five_y_step[5];
    UCHAR five_count, five_prev_count, five_baseline, five_enabled;
    short five_speed;
    DWORD five_suppress_until;
} g_pinch;

static struct {
    UCHAR ResizeAll, AutoSnap, CenterFraction, SidesFraction;
    UCHAR SnapThreshold, ZoomFrac, ZoomFracShift, IgnoreMinMaxInfo;
    UCHAR FivePinchEnable, _pad;
    USHORT FivePinchSpeed;
    int SnapGap;
} g_conf;

static HWND  g_hwnd = NULL;
static UINT  g_wm_taskbar_created = 0;
static UINT  g_wm_tray = 0;
static HINSTANCE g_hinst = NULL;

#define ID_TRAY_TOGGLE 1001
#define ID_TRAY_EXIT   1002

#ifdef DEBUG
static void tplog(const char *fmt, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e)
{
    char _b[256]; HANDLE h; DWORD w;
    wsprintfA(_b, fmt, a, b, c, d, e);
    h = CreateFileA("tplog.txt", FILE_APPEND_DATA, FILE_SHARE_READ,
                    NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        WriteFile(h, _b, lstrlenA(_b), &w, NULL);
        WriteFile(h, "\r\n", 2, &w, NULL);
        CloseHandle(h);
    }
}
#else
#define tplog(f,a,b,c,d,e) ((void)0)
#endif

/* ========================================================================
 * SECTION 3: HID API Loading (hid.dll)
 * ======================================================================== */

static NTSTATUS (NTAPI *_HidP_GetCaps)(PHIDP_PREPARSED_DATA, HIDP_CAPS*);
static NTSTATUS (NTAPI *_HidP_GetLinkCollectionNodes)(HIDP_LINK_COLLECTION_NODE*, PULONG, PHIDP_PREPARSED_DATA);
static NTSTATUS (NTAPI *_HidP_GetUsageValue)(HIDP_REPORT_TYPE, USAGE, USHORT, USAGE, PULONG, PHIDP_PREPARSED_DATA, PCHAR, ULONG);
static int _hid_dll_loaded;

static void LoadHidDll(void)
{
    HMODULE h;
    if (_hid_dll_loaded) return;
    _hid_dll_loaded = -1;
    h = LoadLibraryA("hid.dll");
    if (!h) return;
    _HidP_GetCaps = (void*)GetProcAddress(h, "HidP_GetCaps");
    _HidP_GetLinkCollectionNodes = (void*)GetProcAddress(h, "HidP_GetLinkCollectionNodes");
    _HidP_GetUsageValue = (void*)GetProcAddress(h, "HidP_GetUsageValue");
    if (_HidP_GetCaps && _HidP_GetLinkCollectionNodes && _HidP_GetUsageValue)
        _hid_dll_loaded = 1;
}

static HANDLE _hid_cached_hDevice;
static BYTE  *_hid_preparsed_buf;
static ULONG  _hid_preparsed_size;
static HIDP_CAPS _hid_caps;
static HIDP_LINK_COLLECTION_NODE _hid_nodes[16];
static ULONG _hid_node_count;

static PHIDP_PREPARSED_DATA GetHidPreparsedData(HANDLE hDevice)
{
    UINT sz = 0;
    if (hDevice == _hid_cached_hDevice && _hid_preparsed_buf)
        return (PHIDP_PREPARSED_DATA)_hid_preparsed_buf;
    _hid_cached_hDevice = NULL;
    if (_hid_preparsed_buf) { free(_hid_preparsed_buf); _hid_preparsed_buf = NULL; }
    _hid_preparsed_size = 0;
    _hid_node_count = 0;
    if (GetRawInputDeviceInfoA(hDevice, RIDI_PREPARSEDDATA, NULL, &sz) != 0 || sz == 0)
        return NULL;
    _hid_preparsed_buf = (BYTE*)malloc(sz);
    if (!_hid_preparsed_buf) return NULL;
    if (GetRawInputDeviceInfoA(hDevice, RIDI_PREPARSEDDATA, _hid_preparsed_buf, &sz) != sz) {
        free(_hid_preparsed_buf); _hid_preparsed_buf = NULL;
        return NULL;
    }
    _hid_preparsed_size = sz;
    _hid_cached_hDevice = hDevice;
    _HidP_GetCaps((PHIDP_PREPARSED_DATA)_hid_preparsed_buf, &_hid_caps);
    if (_hid_caps.NumberLinkCollectionNodes > 0) {
        _hid_node_count = _hid_caps.NumberLinkCollectionNodes;
        if (_hid_node_count > 16) _hid_node_count = 16;
        _HidP_GetLinkCollectionNodes(_hid_nodes, &_hid_node_count,
            (PHIDP_PREPARSED_DATA)_hid_preparsed_buf);
    }
    return (PHIDP_PREPARSED_DATA)_hid_preparsed_buf;
}

/* ========================================================================
 * SECTION 4: Raw Input Registration & Touchpad Parsing
 * ======================================================================== */

static void EnableTouchpadRawInput(int enable)
{
    if (!g_hwnd) return;
    if (enable && !g_pinch.registered) {
        RAWINPUTDEVICE rid;
        mem00(&rid, sizeof(rid));
        rid.usUsagePage = 0x0D;  /* HID_USAGE_PAGE_DIGITIZER */
        rid.usUsage     = 0x05;  /* HID_USAGE_DIGITIZER_TOUCH_PAD */
        rid.dwFlags     = RIDEV_INPUTSINK;
        rid.hwndTarget  = g_hwnd;
        if (RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
            g_pinch.registered = 1;
            g_pinch.active = 1;
        }
    } else if (!enable && g_pinch.registered) {
        RAWINPUTDEVICE rid;
        mem00(&rid, sizeof(rid));
        rid.usUsagePage = 0x0D;
        rid.usUsage     = 0x05;
        rid.dwFlags     = RIDEV_REMOVE;
        RegisterRawInputDevices(&rid, 1, sizeof(rid));
        g_pinch.registered = 0;
        g_pinch.active = 0;
    }
}

static void ParseTouchpadHIDReport(const BYTE *raw_data, DWORD size, HANDLE hDevice)
{
    LONG all_x[5], all_y[5];
    BYTE found = 0, use_hid_api = 0;
    PHIDP_PREPARSED_DATA ppd;
    ULONG val;
    BYTE i, si, sj;

    /* Strategy A: HID API */
    LoadHidDll();
    if (_hid_dll_loaded == 1) {
        ppd = GetHidPreparsedData(hDevice);
        if (ppd && _hid_node_count >= 1 && _hid_node_count <= 16) {
            LONG contactCount = 0;
            val = 0;
            _HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER, 0,
                HID_USAGE_DIGITIZER_CONTACTCOUNT, &val, ppd,
                (PCHAR)raw_data, size);
            if (val > 0 && val <= 5) {
                contactCount = (LONG)val;
                use_hid_api = 1;
                for (i = 0; i < (BYTE)contactCount && found < 5; i++) {
                    USHORT lc = i + 1;  // link collections 1..N
                    val = 0;
                    _HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, lc,
                        HID_USAGE_GENERIC_X, &val, ppd,
                        (PCHAR)raw_data, size);
                    all_x[found] = (LONG)val;
                    val = 0;
                    _HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, lc,
                        HID_USAGE_GENERIC_Y, &val, ppd,
                        (PCHAR)raw_data, size);
                    all_y[found] = (LONG)val;
                    found++;
                }
            }
        }
    }

    /* Strategy B: Byte-offset fallback for Precision Touchpad */
    if (!use_hid_api) {
        BYTE bpc, count;
        const BYTE *contacts;
        DWORD data_len;
        if (size < 5) { g_pinch.five_count = 0; return; }
        count = raw_data[size - 3];
        if (count > 5) { count = raw_data[size - 2]; if (count > 5) { g_pinch.five_count = 0; return; } }
        if (count == 0) { g_pinch.five_count = 0; return; }
        data_len = size - 3;
        bpc = (BYTE)(data_len / count);
        if (bpc < 5) bpc = 8;
        contacts = raw_data + 1;
        for (i = 0; i < count && found < 5; i++) {
            const BYTE *c = contacts + (DWORD)i * bpc;
            if (c + 5 > raw_data + size) break;
            if (c[0] & 0x01) {
                all_x[found] = c[1] | ((LONG)c[2] << 8);
                all_y[found] = c[3] | ((LONG)c[4] << 8);
                found++;
            }
        }
    }

    /* Sort by X */
    for (si = 0; si < found; si++)
        for (sj = si + 1; sj < found; sj++)
            if (all_x[si] > all_x[sj]) {
                LONG t = all_x[si]; all_x[si] = all_x[sj]; all_x[sj] = t;
                t = all_y[si]; all_y[si] = all_y[sj]; all_y[sj] = t;
            }

    g_pinch.five_count = found;
    for (i = 0; i < found; i++) {
        g_pinch.five_x[i] = all_x[i];
        g_pinch.five_y[i] = all_y[i];
    }
}

/* ========================================================================
 * SECTION 5: Window Manipulation Functions
 * ======================================================================== */

static int IsResizable(HWND hwnd)
{
    LONG_PTR style = GetWindowLongPtr(hwnd, GWL_STYLE);
    return (style & WS_THICKFRAME) || g_conf.ResizeAll;
}

static UINT GetDpiForWindow(HWND hwnd)
{
    /* Try shcore.dll (Win8.1+) */
    HMODULE h = LoadLibraryA("shcore.dll");
    if (h) {
        HRESULT (WINAPI *fn)(HMONITOR, int, UINT*, UINT*);
        fn = (void*)GetProcAddress(h, "GetDpiForMonitor");
        if (fn) {
            HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            UINT x = 96, y = 96;
            if (SUCCEEDED(fn(hm, 0, &x, &y))) { FreeLibrary(h); return x; }
        }
        FreeLibrary(h);
    }
    /* Fallback to system DPI */
    { HDC dc = GetDC(NULL); int dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(NULL, dc); return dpi; }
}

static void GetMinMaxInfo(HWND hwnd, POINT *Min, POINT *Max)
{
    MINMAXINFO mmi;
    mem00(&mmi, sizeof(mmi));
    mmi.ptMinTrackSize.x = GetSystemMetrics(SM_CXMINTRACK);
    mmi.ptMinTrackSize.y = GetSystemMetrics(SM_CYMINTRACK);
    mmi.ptMaxTrackSize.x = GetSystemMetrics(SM_CXMAXTRACK);
    mmi.ptMaxTrackSize.y = GetSystemMetrics(SM_CYMAXTRACK);
    *Min = mmi.ptMinTrackSize;
    *Max = mmi.ptMaxTrackSize;
    if (!g_conf.IgnoreMinMaxInfo) {
        DWORD_PTR ret;
        SendMessageTimeout(hwnd, WM_GETMINMAXINFO, 0, (LPARAM)&mmi,
            SMTO_ABORTIFHUNG, 32, &ret);
        *Min = mmi.ptMinTrackSize;
        *Max = mmi.ptMaxTrackSize;
    }
}

static int CLAMPWL(int w, const rgMMI_t *m) { return CLAMP(m->Min.x, w, m->Max.x); }
static int CLAMPHL(int h, const rgMMI_t *m) { return CLAMP(m->Min.y, h, m->Max.y); }
static int ISCLAMPEDWL(int x, const rgMMI_t *m) { return m->Min.x <= x && x <= m->Max.x; }
static int ISCLAMPEDHL(int y, const rgMMI_t *m) { return m->Min.y <= y && y <= m->Max.y; }

static HMONITOR GetMonitorInfoFromWin(HWND hwnd, MONITORINFO *mi)
{
    mi->cbSize = sizeof(*mi);
    HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    GetMonitorInfo(hm, mi);
    return hm;
}

static void RestoreToMonitorSize(HWND hwnd, RECT *wnd)
{
    MONITORINFO mi;
    WINDOWPLACEMENT wndpl;
    wndpl.length = sizeof(wndpl);
    if (!GetWindowPlacement(hwnd, &wndpl)) return;
    mem00(&mi, sizeof(mi)); mi.cbSize = sizeof(mi);
    GetMonitorInfoFromWin(hwnd, &mi);
    wndpl.rcNormalPosition = mi.rcWork;
    wndpl.showCmd = SW_RESTORE;
    SetWindowPlacement(hwnd, &wndpl);
    *wnd = mi.rcWork;
}

/* ========================================================================
 * SECTION 5b: Edge Detection
 * ======================================================================== */

static void SetEdgeAndOffsetCF(const RECT *wnd, UCHAR centerfrac, POINT pt)
{
    int ww = wnd->right - wnd->left, wh = wnd->bottom - wnd->top;
    int SideS = (100 - centerfrac) / 2, CenteR = 100 - SideS;

    if (pt.x - wnd->left < (ww * SideS) / 100) {
        g_state.resize.x = RZ_LEFT;
        g_state.offset.x = pt.x - wnd->left;
    } else if (pt.x - wnd->left < (ww * CenteR) / 100) {
        g_state.resize.x = RZ_XCENTER;
        g_state.offset.x = pt.x;
    } else {
        g_state.resize.x = RZ_RIGHT;
        g_state.offset.x = wnd->right - pt.x;
    }
    if (pt.y - wnd->top < (wh * SideS) / 100) {
        g_state.resize.y = RZ_TOP;
        g_state.offset.y = pt.y - wnd->top;
    } else if (pt.y - wnd->top < (wh * CenteR) / 100) {
        g_state.resize.y = RZ_YCENTER;
        g_state.offset.y = pt.y;
    } else {
        g_state.resize.y = RZ_BOTTOM;
        g_state.offset.y = wnd->bottom - pt.y;
    }
    g_state.origin.right  = wnd->right;
    g_state.origin.bottom = wnd->bottom;
}

static void SetEdgeToClosestSide(const RECT *wnd, POINT pt)
{
    int W = wnd->right - wnd->left, H = wnd->bottom - wnd->top;
    int x = pt.x - wnd->left, y = pt.y - wnd->top;
    char TR = y * W <= H * x, TL = (H - y) * W >= H * x;
    if (TR) {
        if (TL) { g_state.resize.y = RZ_TOP;    g_state.offset.y = pt.y - wnd->top; }
        else    { g_state.resize.x = RZ_RIGHT;  g_state.offset.x = wnd->right - pt.x; }
    } else {
        if (TL) { g_state.resize.x = RZ_LEFT;   g_state.offset.x = pt.x - wnd->left; }
        else    { g_state.resize.y = RZ_BOTTOM; g_state.offset.y = wnd->bottom - pt.y; }
    }
}

static void SetEdgeAndOffset(const RECT *wnd, POINT pt)
{
    SetEdgeAndOffsetCF(wnd, g_conf.CenterFraction, pt);
    if (g_conf.SidesFraction == g_conf.CenterFraction || g_conf.SidesFraction == 255)
        return;
    if (g_state.resize.x != RZ_XCENTER || g_state.resize.y != RZ_YCENTER) {
        SetEdgeAndOffsetCF(wnd, g_conf.SidesFraction, pt);
        if (g_conf.SidesFraction > g_conf.CenterFraction)
            SetEdgeToClosestSide(wnd, pt);
    }
}

static void ResizeSnap(int *px, int *py, int *pw, int *ph, UCHAR pthx, UCHAR pthy)
{
    MONITORINFO mi;
    if (!g_state.snap || !g_state.hwnd) return;
    mem00(&mi, sizeof(mi)); mi.cbSize = sizeof(mi);
    GetMonitorInfoFromWin(g_state.hwnd, &mi);
    if (abs(*px - mi.rcWork.left)   < pthx) *px = mi.rcWork.left;
    if (abs(*py - mi.rcWork.top)    < pthy) *py = mi.rcWork.top;
    if (abs((*px + *pw) - mi.rcWork.right)  < pthx) *px = mi.rcWork.right - *pw;
    if (abs((*py + *ph) - mi.rcWork.bottom) < pthy) *py = mi.rcWork.bottom - *ph;
}

/* ========================================================================
 * SECTION 5c: ActionZoom — The Core Resize Engine
 * ======================================================================== */

static int ActionZoom(HWND hwnd, short delta, short center)
{
    if (!IsResizable(hwnd)) return 0;

    RECT rc, orc;
    GetWindowRect(hwnd, &rc);
    if (IsZoomed(hwnd)) RestoreToMonitorSize(hwnd, &rc);
    SetEdgeAndOffset(&rc, g_state.prevpt);
    orc = rc;

    int left = 0, right = 0, top = 0, bottom = 0;
    int div = g_state.shift ? g_conf.ZoomFracShift : g_conf.ZoomFrac;
    UCHAR T = g_state.shift ? 1 : g_conf.SnapThreshold / 2 + 1;
    int ctrl_down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    UCHAR CT = (!center ^ !ctrl_down)
               || (g_state.resize.x == RZ_XCENTER && g_state.resize.y == RZ_YCENTER);

    if (!g_conf.AutoSnap
        || (CT && (g_state.resize.x == RZ_XCENTER || g_state.resize.y == RZ_YCENTER)))
        T = 1;

    /* Scale step size proportionally to |delta| for fine-grained control.
     * When |delta| == five_speed, effective divisor = div (original behavior).
     * When |delta| < five_speed, effective divisor > div → smaller, finer steps. */
    int mag = (delta < 0) ? -delta : delta;
    if (mag < 1) mag = 1;
    {
        int speed_base = (int)g_pinch.five_speed;
        if (speed_base < 1) speed_base = 240;
        div = (div * speed_base) / mag;
        if (div < 2) div = 2;
    }

    rgMMI_t mmi;
    GetMinMaxInfo(hwnd, &mmi.Min, &mmi.Max);

    /* X-axis */
    if (g_state.resize.x == RZ_LEFT) {
        right = max(T, (rc.right - rc.left) / div);
        g_state.resize.x = RZ_RIGHT;
    } else if (g_state.resize.x == RZ_RIGHT) {
        left  = max(T, (rc.right - rc.left) / div);
        g_state.resize.x = RZ_LEFT;
    } else if (g_state.resize.x == RZ_XCENTER && CT) {
        left  = max(T, (g_state.prevpt.x - rc.left) / div);
        right = max(T, (rc.right - g_state.prevpt.x) / div);
    }

    /* Y-axis */
    if (g_state.resize.y == RZ_TOP) {
        bottom = max(T, (rc.bottom - rc.top) / div);
        g_state.resize.y = RZ_BOTTOM;
    } else if (g_state.resize.y == RZ_BOTTOM) {
        top    = max(T, (rc.bottom - rc.top) / div);
        g_state.resize.y = RZ_TOP;
    } else if (g_state.resize.y == RZ_YCENTER && CT) {
        top    = max(T, (g_state.prevpt.y - rc.top) / div);
        bottom = max(T, (rc.bottom - g_state.prevpt.y) / div);
    }

    /* Apply zoom */
    if (delta < 0) { rc.left += left; rc.right -= right; rc.top += top; rc.bottom -= bottom; }
    else           { rc.left -= left; rc.right += right; rc.top -= top; rc.bottom += bottom; }

    int x = rc.left, y = rc.top, w = rc.right - rc.left, h = rc.bottom - rc.top;

    g_state.hwnd = hwnd;
    g_state.snap = g_conf.AutoSnap;

    ResizeSnap(&x, &y, &w, &h,
        min(max(left, right) - 1, g_conf.SnapThreshold),
        min(max(top, bottom) - 1, g_conf.SnapThreshold));

    if (g_state.resize.x == RZ_LEFT)  x = x + w - CLAMPWL(w, &mmi);
    if (g_state.resize.y == RZ_TOP)   y = y + h - CLAMPHL(h, &mmi);
    if (g_state.resize.x == RZ_XCENTER && !ISCLAMPEDWL(w, &mmi)) x = orc.left;
    if (g_state.resize.y == RZ_YCENTER && !ISCLAMPEDHL(h, &mmi)) y = orc.top;
    w = CLAMPWL(w, &mmi);
    h = CLAMPHL(h, &mmi);

    SetWindowPos(hwnd, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    return 1;
}

/* ========================================================================
 * SECTION 6: Five-Finger Gesture Processing
 * ======================================================================== */

static void ProcessFiveFingerFrame(void)
{
    if (!g_pinch.five_enabled) return;

    /* Drop baseline when too few fingers */
    if (g_pinch.five_count < 4) {
        if (g_pinch.five_baseline)
            tplog("5F:reset cnt=%u", (DWORD)g_pinch.five_count, 0,0,0,0);
        g_pinch.five_baseline = 0;
        g_pinch.five_prev_count = g_pinch.five_count;
        return;
    }

    /* Transition 4→5: thumb just landed — shift saved steps right,
     * keep old step values for fingers 1-4, set fresh step for thumb. */
    if (g_pinch.five_prev_count == 4 && g_pinch.five_count == 5
        && g_pinch.five_baseline) {
        BYTE k;
        for (k = 4; k > 0; k--)
            g_pinch.five_y_step[k] = g_pinch.five_y_step[k - 1];
        g_pinch.five_y_step[0] = g_pinch.five_y[0];
        tplog("5F:4to5 step0=%d", (DWORD)(int)g_pinch.five_y_step[0], 0,0,0,0);
        g_pinch.five_prev_count = 5;
        return;
    }

    /* First time we have enough fingers — set baseline */
    if (!g_pinch.five_baseline) {
        BYTE k;
        for (k = 0; k < 5; k++) {
            g_pinch.five_y_start[k] = g_pinch.five_y[k];
            g_pinch.five_y_step[k]  = g_pinch.five_y[k];
        }
        g_pinch.five_baseline = 1;
        g_pinch.five_suppress_until = GetTickCount() + 1000;

        GetCursorPos(&g_pinch.init_pt);
        {
            HWND hwnd_pt = WindowFromPoint(g_pinch.init_pt);
            g_pinch.init_hwnd = GetAncestor(hwnd_pt, GA_ROOT);
        }
        if (!g_pinch.init_hwnd || !IsWindow(g_pinch.init_hwnd)
            || g_pinch.init_hwnd == GetShellWindow()
            || g_pinch.init_hwnd == GetDesktopWindow()
            || !IsResizable(g_pinch.init_hwnd))
            { g_pinch.five_baseline = 0; goto done; }
        {
            TCHAR wclass[32];
            if (GetClassName(g_pinch.init_hwnd, wclass, 32)
                && (!lstrcmpi(wclass, TEXT("Progman"))
                 || !lstrcmpi(wclass, TEXT("WorkerW"))))
                { g_pinch.five_baseline = 0; goto done; }
        }
        tplog("5F:base cnt=%u y0=%d",
              (DWORD)g_pinch.five_count,
              (DWORD)(int)g_pinch.five_y[0],
              (DWORD)(int)(g_pinch.five_count >= 5 ? g_pinch.five_y[4] : 0),
              0, 0);
        /* If baseline set with 4 fingers, wait for 5th before processing */
        if (g_pinch.five_count < 5) goto done;
    }

    /* Need 5 fingers to process gestures */
    if (g_pinch.five_count != 5) goto done;

    {
        LONG f0_dy = g_pinch.five_y[0] - g_pinch.five_y_step[0];
        LONG others_dy = 0;
        BYTE k;
        for (k = 1; k < 5; k++)
            others_dy += g_pinch.five_y[k] - g_pinch.five_y_step[k];
        others_dy /= 4;

        short wd = 0, spd = g_pinch.five_speed;

        /* Gesture detection: two modes, both proportional to finger speed.
         *
         * Mode 1 — Swipe: only thumb (finger 0) moves, other four stay still.
         *   Thumb UP   (f0_dy < 0) → shrink (-wd)
         *   Thumb DOWN (f0_dy > 0) → expand (+wd)
         *   Speed = |f0_dy| — small thumb moves give fine control.
         *
         * Mode 2 — Pinch: thumb and other fingers move in opposite directions.
         *   Thumb UP + others DOWN → shrink (-wd)
         *   Thumb DOWN + others UP → expand (+wd)
         *   Speed = |f0_dy - others_dy|. */
        {
            LONG abs_f0   = (f0_dy < 0) ? -f0_dy : f0_dy;
            LONG abs_oth  = (others_dy < 0) ? -others_dy : others_dy;
            LONG pinch_dy = f0_dy - others_dy;   /* + = expand, - = pinch */
            LONG abs_pinch = (pinch_dy < 0) ? -pinch_dy : pinch_dy;

            if (abs_f0 > 8 && abs_oth < 4) {
                /* Mode 1: Swipe — only thumb moves */
                wd = (short)(f0_dy * spd / 40);
                if (wd == 0) wd = (f0_dy < 0) ? -1 : 1;
                tplog("5F:SWIPE f0=%d wd=%d", (DWORD)(int)f0_dy, (DWORD)(int)wd, 0,0,0);
            } else if (abs_pinch > 8 && abs_oth >= 4) {
                /* Mode 2: Pinch — thumb and others oppose */
                wd = (short)(pinch_dy * spd / 40);
                if (wd == 0) wd = (pinch_dy < 0) ? -1 : 1;
                tplog("5F:PINCH f0=%d oth=%d dy=%d wd=%d",
                      (DWORD)(int)f0_dy, (DWORD)(int)others_dy,
                      (DWORD)(int)pinch_dy, (DWORD)(int)wd, 0);
            }
        }

        if (wd != 0) {
            g_pinch.five_suppress_until = GetTickCount() + 1000;
            for (k = 0; k < 5; k++) g_pinch.five_y_step[k] = g_pinch.five_y[k];
            if (!g_pinch.init_hwnd || !IsWindow(g_pinch.init_hwnd)
                || !IsResizable(g_pinch.init_hwnd))
                { g_pinch.five_baseline = 0; goto done; }
            g_state.hwnd   = g_pinch.init_hwnd;
            g_state.prevpt = g_pinch.init_pt;
            ActionZoom(g_state.hwnd, wd, 0);
        }
    }

done:
    g_pinch.five_prev_count = g_pinch.five_count;
}

/* ========================================================================
 * SECTION 7: Tray Icon
 * ======================================================================== */

static NOTIFYICONDATAA g_nid;

static void InitTray(HWND hwnd)
{
    g_wm_taskbar_created = RegisterWindowMessageA("TaskbarCreated");
    mem00(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(NOTIFYICONDATAA);
    g_nid.hWnd   = hwnd;
    g_nid.uID    = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = g_wm_tray;
    g_nid.hIcon  = LoadIconA(g_hinst, MAKEINTRESOURCEA(101));
    lstrcpyA(g_nid.szTip, "WindowPinch");
    Shell_NotifyIconA(NIM_ADD, &g_nid);
}

static void UpdateTrayIcon(void)
{
    lstrcpyA(g_nid.szTip, g_conf.FivePinchEnable ? "WindowPinch - On" : "WindowPinch - Off");
    Shell_NotifyIconA(NIM_MODIFY, &g_nid);
}

static void ShowTrayMenu(HWND hwnd)
{
    POINT pt; HMENU menu;
    GetCursorPos(&pt);
    menu = CreatePopupMenu();
    AppendMenuA(menu, MF_STRING | (g_conf.FivePinchEnable ? MF_CHECKED : MF_UNCHECKED),
                ID_TRAY_TOGGLE, "Pinch Zoom Enabled");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, ID_TRAY_EXIT, "Exit");
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(menu);
}

static void RemoveTray(void) { Shell_NotifyIconA(NIM_DELETE, &g_nid); }

static void TogglePinch(void)
{
    g_conf.FivePinchEnable = !g_conf.FivePinchEnable;
    EnableTouchpadRawInput(g_conf.FivePinchEnable != 0);
    UpdateTrayIcon();
}

/* ========================================================================
 * SECTION 8: Configuration
 * ======================================================================== */

static void GetIniPath(char *buf, size_t bufsz)
{
    char *p;
    GetModuleFileNameA(NULL, buf, (DWORD)bufsz);
    p = buf + lstrlenA(buf);
    while (p > buf && *p != '.' && *p != '\\') p--;
    if (*p == '.') lstrcpyA(p, ".ini");
    else lstrcatA(buf, ".ini");
}

static void ReadConfig(const char *inipath)
{
    g_conf.FivePinchEnable  = GetPrivateProfileIntA("General", "FivePinchEnable", 1, inipath);
    g_conf.FivePinchSpeed   = (USHORT)GetPrivateProfileIntA("General", "FivePinchSpeed", 240, inipath);
    g_conf.ZoomFrac         = (UCHAR)GetPrivateProfileIntA("General", "ZoomFrac", 16, inipath);
    g_conf.ZoomFracShift    = (UCHAR)GetPrivateProfileIntA("General", "ZoomFracShift", 64, inipath);
    g_conf.CenterFraction   = (UCHAR)GetPrivateProfileIntA("General", "CenterFraction", 24, inipath);
    g_conf.SidesFraction    = (UCHAR)GetPrivateProfileIntA("General", "SidesFraction", 255, inipath);
    g_conf.SnapThreshold    = (UCHAR)GetPrivateProfileIntA("General", "SnapThreshold", 20, inipath);
    g_conf.AutoSnap         = (UCHAR)GetPrivateProfileIntA("General", "AutoSnap", 0, inipath);
    g_conf.ResizeAll        = (UCHAR)GetPrivateProfileIntA("General", "ResizeAll", 1, inipath);
    g_conf.IgnoreMinMaxInfo = (UCHAR)GetPrivateProfileIntA("General", "IgnoreMinMaxInfo", 0, inipath);
    g_conf.SnapGap          = GetPrivateProfileIntA("General", "SnapGap", 0, inipath);

    if (g_conf.CenterFraction > 100) g_conf.CenterFraction = 24;
    if (g_conf.SidesFraction == 255) g_conf.SidesFraction = g_conf.CenterFraction;
    if (g_conf.ZoomFrac < 2)  g_conf.ZoomFrac = 16;
    if (g_conf.ZoomFracShift < 2) g_conf.ZoomFracShift = 64;
    if (g_conf.FivePinchSpeed < 60)  g_conf.FivePinchSpeed = 60;
    if (g_conf.FivePinchSpeed > 1200) g_conf.FivePinchSpeed = 1200;

    g_pinch.five_enabled = g_conf.FivePinchEnable;
    g_pinch.five_speed   = (short)g_conf.FivePinchSpeed;
}

/* ========================================================================
 * SECTION 9: Window Procedure & Entry Point
 * ======================================================================== */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    /* Handle WM_INPUT before the switch */
    if (msg == WM_INPUT) {
        if (g_pinch.active && g_conf.FivePinchEnable) {
            UINT ds = 0;
            if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, NULL, &ds,
                               sizeof(RAWINPUTHEADER)) == 0 && ds > 0 && ds <= 256) {
                BYTE buf[256];
                if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, buf,
                                    &ds, sizeof(RAWINPUTHEADER)) == ds) {
                    RAWINPUT *raw = (RAWINPUT*)buf;
                    if (raw->header.dwType == RIM_TYPEHID) {
                        ParseTouchpadHIDReport(raw->data.hid.bRawData,
                            raw->data.hid.dwSizeHid, raw->header.hDevice);
                        ProcessFiveFingerFrame();
                    }
                }
            }
        }
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }

    if (msg == g_wm_tray) {
        switch (LOWORD(lParam)) {
        case WM_LBUTTONUP:  TogglePinch(); break;
        case WM_RBUTTONUP:  ShowTrayMenu(hwnd); break;
        }
        return 0;
    }

    if (msg == g_wm_taskbar_created) {
        RemoveTray();
        InitTray(hwnd);
        return 0;
    }

    switch (msg) {
    case WM_DESTROY:
        RemoveTray();
        PostQuitMessage(0);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_TRAY_TOGGLE: TogglePinch(); break;
        case ID_TRAY_EXIT:   DestroyWindow(hwnd); break;
        }
        return 0;
    }
    return DefWindowProc(hwnd, msg, wParam, lParam);
}

/* Custom entry point — AltSnap-style, no CRT startup code needed */
void WINAPI unfuckWinMain(void)
{
    HINSTANCE hInstance = GetModuleHandle(NULL);
    WNDCLASSA wc;
    char inipath[MAX_PATH];
    MSG msg;

    GetIniPath(inipath, sizeof(inipath));
    mem00(&g_conf, sizeof(g_conf));
    ReadConfig(inipath);
    g_hinst = hInstance;

    g_wm_tray = RegisterWindowMessageA("WindowPinchTray");

    mem00(&wc, sizeof(wc));
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = "WindowPinchClass";
    if (!RegisterClassA(&wc)) return;

    g_hwnd = CreateWindowExA(0, "WindowPinchClass", "WindowPinch", WS_POPUP,
                             0, 0, 0, 0, NULL, NULL, hInstance, NULL);
    if (!g_hwnd) return;

    InitTray(g_hwnd);
    if (g_conf.FivePinchEnable) EnableTouchpadRawInput(1);

    while (GetMessage(&msg, NULL, 0, 0))
        DispatchMessage(&msg);

    EnableTouchpadRawInput(0);
}

