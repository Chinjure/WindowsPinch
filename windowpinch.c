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
#include <limits.h>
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

typedef struct _HIDP_BUTTON_CAPS {
    USAGE UsagePage;
    UCHAR ReportID;
    BOOLEAN IsAlias;
    USHORT BitField;
    USHORT LinkCollection;
    USAGE LinkUsage;
    USAGE LinkUsagePage;
    BOOLEAN IsRange;
    BOOLEAN IsStringRange;
    BOOLEAN IsDesignatorRange;
    BOOLEAN IsAbsolute;
    ULONG Reserved[10];
    union {
        struct {
            USAGE UsageMin, UsageMax;
            USHORT StringMin, StringMax;
            USHORT DesignatorMin, DesignatorMax;
            USHORT DataIndexMin, DataIndexMax;
        } Range;
        struct {
            USAGE Usage, Reserved1;
            USHORT StringIndex, Reserved2;
            USHORT DesignatorIndex, Reserved3;
            USHORT DataIndex, Reserved4;
        } NotRange;
    };
} HIDP_BUTTON_CAPS, *PHIDP_BUTTON_CAPS;

typedef struct _HIDP_VALUE_CAPS {
    USAGE UsagePage;
    UCHAR ReportID;
    BOOLEAN IsAlias;
    USHORT BitField;
    USHORT LinkCollection;
    USAGE LinkUsage;
    USAGE LinkUsagePage;
    BOOLEAN IsRange;
    BOOLEAN IsStringRange;
    BOOLEAN IsDesignatorRange;
    BOOLEAN IsAbsolute;
    BOOLEAN HasNull;
    UCHAR Reserved;
    USHORT BitSize;
    USHORT ReportCount;
    USHORT Reserved2[5];
    ULONG UnitsExp;
    ULONG Units;
    LONG LogicalMin, LogicalMax;
    LONG PhysicalMin, PhysicalMax;
    union {
        struct {
            USAGE UsageMin, UsageMax;
            USHORT StringMin, StringMax;
            USHORT DesignatorMin, DesignatorMax;
            USHORT DataIndexMin, DataIndexMax;
        } Range;
        struct {
            USAGE Usage, Reserved1;
            USHORT StringIndex, Reserved2;
            USHORT DesignatorIndex, Reserved3;
            USHORT DataIndex, Reserved4;
        } NotRange;
    };
} HIDP_VALUE_CAPS, *PHIDP_VALUE_CAPS;

/* HIDP_STATUS_SUCCESS = (0<<28)|(0x11<<16)|0 — facility 0x11 (HIDP) */
#define HIDP_STATUS_SUCCESS ((NTSTATUS)0x00110000)

#ifndef HID_USAGE_DIGITIZER_TIP_PRESSURE
#define HID_USAGE_DIGITIZER_TIP_PRESSURE 0x30
#endif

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
    UCHAR five_count, five_baseline, five_enabled;
    UCHAR skip_zoom;        /* WM_INPUT backlogged: parse state, skip resize */
    short five_speed;
    DWORD five_suppress_until;
    DWORD last_contact;     /* tick of last frame with >=1 contact (corner drag) */
    int   phys_btn;         /* Button 1 (physical press): 1/0, -1 unknown */
    LONG  phys_press;       /* max Tip Pressure this frame, -1 unavailable */
    LONG  press_max;        /* Tip Pressure logical max, 0 = no field */
    UCHAR phys_capable;     /* 0=unknown, 1=device reports the press button,
                               2=no button (pressure / mouse fallback) */
    UCHAR phys_btn_usage;   /* press button usage: 1 (clickpad) or 2 (ext.) */
    UCHAR press_capable;    /* 0=unknown, 1=Tip Pressure available, 2=no */
    UCHAR phys_prev;        /* previous press state (edge detection) */
} g_pinch;

/* Corner press-and-drag state machine (see SECTION 5e). Written from the
 * WH_MOUSE_LL callback and the WndProc (WM_INPUT / WM_APP_DRAG_MOVE), all of
 * which run on the one message-loop thread — low-level hook callbacks are
 * dispatched from the installing thread's GetMessage — so plain assignments
 * are race-free. If the hook ever moves to another thread, revisit this. */
enum dragState { DS_IDLE = 0, DS_PRESSED, DS_LOCKED, DS_DRAGGING };

static struct {
    UCHAR state;            /* enum dragState */
    POINT down_pos;         /* press point (screen coords) */
    POINT anchor;           /* lock anchor = pointer at button-up */
    POINT win_start;        /* window top-left at drag start (after restore) */
    POINT cur;              /* newest pointer position */
    POINT last_pos;         /* last position actually moved to (dedupe) */
    HWND  hwnd;             /* target window (GA_ROOT) */
    DWORD down_until;       /* PRESSED timeout */
    DWORD lock_enter;       /* tick the grab started (double-click detect) */
    DWORD lock_until;       /* LOCKED timeout */
    DWORD no_lock_until;    /* back off locking after a double click */
    DWORD stale_until;      /* DRAGGING inactivity fallback */
    UCHAR pending;          /* WM_APP_DRAG_MOVE posted, not yet handled */
    UCHAR need_init;        /* first DRAGGING frame: restore + rect + cancelmode */
} g_drag;

static struct {
    UCHAR ResizeAll, AutoSnap, CenterFraction, SidesFraction;
    UCHAR SnapThreshold, ZoomFrac, ZoomFracShift, IgnoreMinMaxInfo;
    UCHAR FivePinchEnable, PinchThreshold;
    UCHAR DragLeftCorner, DragThreshold;
    USHORT DragReleaseDelay;
    USHORT FivePinchSpeed;
    int SnapGap;
} g_conf;

static HWND  g_hwnd = NULL;
static HINSTANCE g_hinst = NULL;
static HHOOK g_keyhook = NULL;
static HHOOK g_mousehook = NULL;   /* WH_MOUSE_LL: resident observer for drag */
static UINT  g_wm_taskbar_created = 0;
static UINT  g_wm_tray = 0;

/* Cross-process caches: the target window's WndProc may take 20-50ms per
 * SetWindowPos; re-querying WM_GETMINMAXINFO / GetWindowRect on every frame
 * would add another synchronous round-trip per frame on slow windows. */
static rgMMI_t g_mmi_cache;
static HWND   g_mmi_hwnd;
static DWORD  g_mmi_tick;
static RECT   g_rc_cache;
static HWND   g_rc_hwnd;
static DWORD  g_rc_tick;
static UCHAR  g_rc_valid;

#define ID_TRAY_TOGGLE   1001
#define ID_TRAY_EXIT     1002
#define ID_TRAY_SETTINGS 1003
#define ID_TRAY_DRAG     1004
#define WM_APP_DRAG_MOVE (WM_APP + 1)  /* 0x8001: main thread moves window */
#define ID_UNHOOK_TIMER  0x5100   /* one-shot: remove the keyboard hook */
#define ID_DRAG_TIMER    0x5101   /* periodic: drive drag timeouts */
#define SUPPRESS_MS      1000     /* suppression window after a 5-finger frame */
#define DRAG_TIMER_MS    200      /* drag timeout check period */
#define DRAG_PRESS_MS    5000     /* PRESSED timeout: press without up */
#define DRAG_LOCK_MS     5000     /* LOCKED timeout: no move after click */
#define DRAG_STALE_MS    10000    /* DRAGGING inactivity fallback */
#define DRAG_VERIFY_MS   250      /* after the click, the finger must stay in
                                     contact this long, or it was a tap, not a
                                     physical press, and the grab is dropped */
/* Finger-lift wait: configurable (DragReleaseDelay, default 800) */

/* Settings dialog control IDs */
#define IDD_SETTINGS      102
#define IDC_ZOOM_FRAC     2001
#define IDC_ZOOM_FRAC_SFT 2002
#define IDC_AUTOSTART     2003
#define IDC_DRAG_DELAY    2004

/* Lifetime of cross-process data caches (GetMinMaxInfo, window rect). The
 * target window's WndProc may take 20-50ms per SetWindowPos; re-querying
 * WM_GETMINMAXINFO / GetWindowRect on every frame would add another
 * synchronous round-trip per frame on slow windows. */
#define CACHE_MS        500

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
static void tplogs(const char *fmt, const char *s)
{
    char _b[512]; HANDLE h; DWORD w;
    wsprintfA(_b, fmt, s);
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
#define tplogs(f,s) ((void)0)
#endif

/* ========================================================================
 * SECTION 3: HID API Loading (hid.dll)
 * ======================================================================== */

static NTSTATUS (NTAPI *_HidP_GetCaps)(PHIDP_PREPARSED_DATA, HIDP_CAPS*);
static NTSTATUS (NTAPI *_HidP_GetLinkCollectionNodes)(HIDP_LINK_COLLECTION_NODE*, PULONG, PHIDP_PREPARSED_DATA);
static NTSTATUS (NTAPI *_HidP_GetUsageValue)(HIDP_REPORT_TYPE, USAGE, USHORT, USAGE, PULONG, PHIDP_PREPARSED_DATA, PCHAR, ULONG);
static NTSTATUS (NTAPI *_HidP_GetButtonCaps)(HIDP_REPORT_TYPE, PHIDP_BUTTON_CAPS, PULONG, PHIDP_PREPARSED_DATA);
static NTSTATUS (NTAPI *_HidP_GetUsages)(HIDP_REPORT_TYPE, USAGE, USHORT, PUSAGE, PULONG, PHIDP_PREPARSED_DATA, PCHAR, ULONG);
static NTSTATUS (NTAPI *_HidP_GetValueCaps)(HIDP_REPORT_TYPE, PHIDP_VALUE_CAPS, PULONG, PHIDP_PREPARSED_DATA);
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
    _HidP_GetButtonCaps = (void*)GetProcAddress(h, "HidP_GetButtonCaps");
    _HidP_GetUsages = (void*)GetProcAddress(h, "HidP_GetUsages");
    _HidP_GetValueCaps = (void*)GetProcAddress(h, "HidP_GetValueCaps");
    if (_HidP_GetCaps && _HidP_GetLinkCollectionNodes && _HidP_GetUsageValue
        && _HidP_GetButtonCaps && _HidP_GetUsages && _HidP_GetValueCaps)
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
    if (g_pinch.phys_capable == 0) {
        /* Button 1 (Button page) reports the physical press of a clickpad
         * or pressure-pad: it is set when activation force is applied and
         * cleared when force drops below the threshold, independent of the
         * contacts. Button 2 is the external primary (left) button — some
         * legacy pads (ELAN) report the click button that way. The presence
         * of either decides whether the grab is driven by the touchpad
         * frames (physical press only) or falls back to mouse events
         * (tap-to-click clicks would otherwise grab windows). */
        HIDP_BUTTON_CAPS bcap[32];
        ULONG bc = 32;
        ULONG k;
        g_pinch.phys_capable = 2;
        if (_HidP_GetButtonCaps(HidP_Input, bcap, &bc,
                (PHIDP_PREPARSED_DATA)_hid_preparsed_buf) == HIDP_STATUS_SUCCESS) {
            for (k = 0; k < bc; k++) {
                USAGE umin = bcap[k].IsRange ? bcap[k].Range.UsageMin
                                             : bcap[k].NotRange.Usage;
                USAGE umax = bcap[k].IsRange ? bcap[k].Range.UsageMax
                                             : bcap[k].NotRange.Usage;
                if (bcap[k].UsagePage == HID_USAGE_PAGE_BUTTON
                    && umin <= 1 && umax >= 1) {
                    g_pinch.phys_capable = 1;
                    g_pinch.phys_btn_usage = 1;
                    break;
                }
            }
            if (g_pinch.phys_capable != 1) {
                for (k = 0; k < bc; k++) {
                    USAGE umin = bcap[k].IsRange ? bcap[k].Range.UsageMin
                                                 : bcap[k].NotRange.Usage;
                    USAGE umax = bcap[k].IsRange ? bcap[k].Range.UsageMax
                                                 : bcap[k].NotRange.Usage;
                    if (bcap[k].UsagePage == HID_USAGE_PAGE_BUTTON
                        && umin <= 2 && umax >= 2) {
                        g_pinch.phys_capable = 1;
                        g_pinch.phys_btn_usage = 2;
                        break;
                    }
                }
            }
            for (k = 0; k < bc && k < 16; k++)
                tplog("hid: btncap[%u] pg=%u rng=%u min=%u max=%u",
                    k, bcap[k].UsagePage, bcap[k].IsRange,
                    bcap[k].IsRange ? bcap[k].Range.UsageMin
                                    : bcap[k].NotRange.Usage,
                    bcap[k].IsRange ? bcap[k].Range.UsageMax
                                    : bcap[k].NotRange.Usage);
        } else if (bc > 32) {
            tplog("hid: btncaps overflow=%u", bc, 0, 0, 0, 0);
        }
        tplog("hid: btncaps=%u btn=%u usage=%u", bc, g_pinch.phys_capable,
              g_pinch.phys_btn_usage, 0, 0);
    }
    if (g_pinch.press_capable == 0) {
        /* Tip Pressure (digitizer 0x30, per-contact): the fallback physical
         * press signal for pads without a Button 1 report. */
        HIDP_VALUE_CAPS vcap[32];
        ULONG vc = 32;
        g_pinch.press_capable = 2;
        if (_HidP_GetValueCaps(HidP_Input, vcap, &vc,
                (PHIDP_PREPARSED_DATA)_hid_preparsed_buf) == HIDP_STATUS_SUCCESS) {
            ULONG k;
            for (k = 0; k < vc; k++) {
                if (vcap[k].UsagePage == HID_USAGE_PAGE_DIGITIZER
                    && vcap[k].IsRange
                    && vcap[k].Range.UsageMin <= HID_USAGE_DIGITIZER_TIP_PRESSURE
                    && vcap[k].Range.UsageMax >= HID_USAGE_DIGITIZER_TIP_PRESSURE) {
                    g_pinch.press_capable = 1;
                    g_pinch.press_max = vcap[k].LogicalMax;
                    if (g_pinch.press_max <= 0) g_pinch.press_max = 255;
                    break;
                }
            }
            for (k = 0; k < vc && k < 24; k++)
                tplog("hid: valcap[%u] pg=%u min=%u max=%u lmax=%d",
                    k, vcap[k].UsagePage,
                    vcap[k].IsRange ? vcap[k].Range.UsageMin
                                    : vcap[k].NotRange.Usage,
                    vcap[k].IsRange ? vcap[k].Range.UsageMax
                                    : vcap[k].NotRange.Usage,
                    vcap[k].LogicalMax);
        }
        tplog("hid: valcaps=%u press=%u max=%d", vc, g_pinch.press_capable,
              g_pinch.press_max, 0, 0);
    }
    {
        char devname[128];
        UINT dnlen = sizeof(devname);
        if (GetRawInputDeviceInfoA(hDevice, RIDI_DEVICENAME, devname, &dnlen)
            > 0 && devname[0])
            tplogs("hid: dev=%s", devname);
    }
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
                g_pinch.phys_press = -1;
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
                    if (g_pinch.press_capable == 1) {
                        val = 0;
                        _HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER, lc,
                            HID_USAGE_DIGITIZER_TIP_PRESSURE, &val, ppd,
                            (PCHAR)raw_data, size);
                        if ((LONG)val > g_pinch.phys_press)
                            g_pinch.phys_press = (LONG)val;
                    }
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

    /* Physical press (Button 1, Button page) — set only when sufficient
     * activation force is applied, so tap-to-click never sets it. In hybrid
     * reporting modes the button bytes may be absent from a report of the
     * same frame; keep the last known state then (NOT_FOUND). */
    if (use_hid_api && g_pinch.phys_capable == 1) {
        USAGE btn = g_pinch.phys_btn_usage;
        ULONG n = 1;
        if (_HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0,
                            &btn, &n, ppd, (PCHAR)raw_data, size)
            == HIDP_STATUS_SUCCESS)
            g_pinch.phys_btn = (n == 1 && btn == g_pinch.phys_btn_usage)
                               ? 1 : 0;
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

static void GetMinMaxInfo(HWND hwnd, POINT *Min, POINT *Max)
{
    /* Cache per window: SendMessageTimeout(WM_GETMINMAXINFO) blocks up to
     * 32ms on slow windows (they are busy processing our SetWindowPos), so
     * querying it every frame doubles the per-frame cost there. */
    DWORD now = GetTickCount();
    if (hwnd == g_mmi_hwnd && (int)(now - g_mmi_tick) < CACHE_MS) {
        *Min = g_mmi_cache.Min;
        *Max = g_mmi_cache.Max;
        return;
    }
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
    g_mmi_cache.Min = mmi.ptMinTrackSize;
    g_mmi_cache.Max = mmi.ptMaxTrackSize;
    g_mmi_hwnd = hwnd;
    g_mmi_tick = now;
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
    {   /* Cached rect: we own the window's size during a gesture, so keep
         * our last SetWindowPos result; re-sync with GetWindowRect only
         * every CACHE_MS (covers the user dragging the window mid-gesture). */
        DWORD now = GetTickCount();
        if (g_rc_valid && hwnd == g_rc_hwnd && (int)(now - g_rc_tick) < CACHE_MS)
            rc = g_rc_cache;
        else {
            GetWindowRect(hwnd, &rc);
            g_rc_cache = rc;
            g_rc_hwnd = hwnd;
            g_rc_valid = 1;
            g_rc_tick = now;
        }
    }
    if (IsZoomed(hwnd)) {
        RestoreToMonitorSize(hwnd, &rc);
        /* Remember the maximized (work-area) size as this gesture's zoom
         * cap: GetMinMaxInfo's max track size is the whole screen, so
         * without the cap, zooming back out overshoots the maximized
         * rect and no longer aligns with the screen. */
        g_state.mmi.Max.x = rc.right - rc.left;
        g_state.mmi.Max.y = rc.bottom - rc.top;
    }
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
    /* Cap the max track size at the per-gesture cap set on maximize
     * restore (see above); 0 = no cap (ordinary windows). */
    if (g_state.mmi.Max.x && mmi.Max.x > g_state.mmi.Max.x) mmi.Max.x = g_state.mmi.Max.x;
    if (g_state.mmi.Max.y && mmi.Max.y > g_state.mmi.Max.y) mmi.Max.y = g_state.mmi.Max.y;

    /* X-axis */
    if (g_state.resize.x == RZ_LEFT) {
        right = max(T, (rc.right - rc.left) / div);
        g_state.resize.x = RZ_RIGHT;
    } else if (g_state.resize.x == RZ_RIGHT) {
        left  = max(T, (rc.right - rc.left) / div);
        g_state.resize.x = RZ_LEFT;
    } else if (g_state.resize.x == RZ_XCENTER && CT) {
        /* Pointer in the middle zone: zoom around the window's current
         * center, not the pointer position. Equal steps keep the center
         * fixed regardless of where in the zone the pointer sits. */
        left = right = max(T, (rc.right - rc.left) / (2 * div));
    }

    /* Y-axis */
    if (g_state.resize.y == RZ_TOP) {
        bottom = max(T, (rc.bottom - rc.top) / div);
        g_state.resize.y = RZ_BOTTOM;
    } else if (g_state.resize.y == RZ_BOTTOM) {
        top    = max(T, (rc.bottom - rc.top) / div);
        g_state.resize.y = RZ_TOP;
    } else if (g_state.resize.y == RZ_YCENTER && CT) {
        top = bottom = max(T, (rc.bottom - rc.top) / (2 * div));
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
    g_rc_cache.left   = x;
    g_rc_cache.top    = y;
    g_rc_cache.right  = x + w;
    g_rc_cache.bottom = y + h;
    g_rc_hwnd = hwnd;
    g_rc_valid = 1;
    g_rc_tick = GetTickCount();
    return 1;
}

/* ========================================================================
 * SECTION 5d: Keyboard Hook Lifecycle
 * ======================================================================== */

static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);

/* The low-level keyboard hook blocks injected system-gesture keys
 * (Alt+F4, Win+Up, ...) while a pinch is active. It is global: every key
 * press on the system delivers a message to this process, so mount it
 * only while a pinch is actually in progress and remove it once the
 * suppression period has ended. */
static void EnsureKeyboardHook(void)
{
    if (g_keyhook) return;
    g_keyhook = SetWindowsHookExA(WH_KEYBOARD_LL, LowLevelKeyboardProc,
                                  g_hinst, 0);
    if (g_keyhook)
        KillTimer(g_hwnd, ID_UNHOOK_TIMER);   /* cancel a pending unhook */
}

static void UnhookKeyboard(void)
{
    KillTimer(g_hwnd, ID_UNHOOK_TIMER);
    if (g_keyhook) {
        UnhookWindowsHookEx(g_keyhook);
        g_keyhook = NULL;
    }
}

/* ========================================================================
 * SECTION 5e: Press-and-Drag (WH_MOUSE_LL observer)
 *
 * Interaction: press the physical touchpad button once (down+up while the
 * finger stays in contact) to "grab" the window under the cursor; while the
 * finger stays in contact, pointer movement drags the window (the pointer
 * keeps its position inside the window); lifting the finger releases it.
 * All mouse events are passed through untouched — this section observes.
 *
 * Finger contact is tracked via the WM_INPUT touchpad frames: contact
 * frames keep flowing while a finger is down and the driver reports a
 * zero-contact frame on lift (DragReleaseDelay covers the expiry of that
 * frame). The grab never steals normal input: holding the button and
 * moving (file drags, text selection) abandons the grab in DS_PRESSED.
 * ======================================================================== */

static void DragReset(void)
{
    KillTimer(g_hwnd, ID_DRAG_TIMER);   /* stop the periodic timeout checks */
    mem00(&g_drag, sizeof(g_drag));     /* state back to DS_IDLE */
}

static int IsDraggableTarget(HWND hwnd)
{
    TCHAR wclass[32];
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd)) return 0;
    if (hwnd == GetShellWindow() || hwnd == GetDesktopWindow()) return 0;
    if (GetClassName(hwnd, wclass, 32)
        && (!lstrcmpi(wclass, TEXT("Progman"))
         || !lstrcmpi(wclass, TEXT("WorkerW"))
         || !lstrcmpi(wclass, TEXT("Shell_TrayWnd"))
         || !lstrcmpi(wclass, TEXT("Shell_SecondaryTrayWnd"))))
        return 0;
    return 1;
}

static void DragUp(void)
{
    /* Final alignment to the last pointer position, then release. */
    if (g_drag.state == DS_DRAGGING && IsWindow(g_drag.hwnd)
        && !IsIconic(g_drag.hwnd)
        && (g_drag.cur.x != g_drag.last_pos.x || g_drag.cur.y != g_drag.last_pos.y)) {
        int x = g_drag.win_start.x + (g_drag.cur.x - g_drag.anchor.x);
        int y = g_drag.win_start.y + (g_drag.cur.y - g_drag.anchor.y);
        SetWindowPos(g_drag.hwnd, NULL, x, y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    DragReset();
}

/* Timeout checks, called from the WndProc (WM_INPUT frames and drag moves). */
static void DragTick(void)
{
    DWORD now = GetTickCount();
    switch (g_drag.state) {
    case DS_PRESSED:
        if ((int)(now - g_drag.down_until) >= 0) DragReset();
        break;
    case DS_LOCKED:
        if ((int)(now - g_drag.lock_until) >= 0) { DragReset(); break; }
        if (g_pinch.last_contact
            && (int)(now - g_drag.lock_enter) < DRAG_VERIFY_MS
            && (int)(now - g_pinch.last_contact) >= DRAG_VERIFY_MS) {
            /* Tap-to-click: the finger left right after the click, so this
             * was a tap, not a physical press. Only a physical press keeps
             * the finger in contact, so never grab on a tap. */
            DragReset();
            break;
        }
        if ((int)(now - g_pinch.last_contact) >= g_conf.DragReleaseDelay) DragReset();
        break;
    case DS_DRAGGING:
        if ((int)(now - g_drag.stale_until) >= 0) { DragUp(); break; }
        if ((int)(now - g_pinch.last_contact) >= g_conf.DragReleaseDelay) DragUp();
        break;
    }
}

static void DragMove(void)
{
    g_drag.pending = 0;
    if (g_drag.state != DS_DRAGGING) return;   /* late message after release */
    DragTick();
    if (g_drag.state != DS_DRAGGING) return;
    if (!IsWindow(g_drag.hwnd))            { DragReset(); return; }
    if (IsIconic(g_drag.hwnd))             { DragReset(); return; }
    if (g_drag.need_init) {
        g_drag.need_init = 0;
        /* Mirror dragging a maximized title bar: restore, then follow. */
        if (IsZoomed(g_drag.hwnd))
            ShowWindow(g_drag.hwnd, SW_RESTORE);
        {
            RECT rc;
            if (!GetWindowRect(g_drag.hwnd, &rc)) { DragReset(); return; }
            g_drag.win_start.x = rc.left;
            g_drag.win_start.y = rc.top;
        }
        {
            /* Cancel any button-press/capture left by the click, so a
             * button under the cursor can't fire on the release. */
            HWND cap = GetCapture();
            DWORD_PTR ret;
            SendMessageTimeout(cap ? cap : g_drag.hwnd, WM_CANCELMODE, 0, 0,
                               SMTO_ABORTIFHUNG, 32, &ret);
        }
        g_drag.last_pos.x = g_drag.last_pos.y = INT_MIN;   /* force first move */
    }
    if (g_drag.cur.x == g_drag.last_pos.x && g_drag.cur.y == g_drag.last_pos.y)
        return;                                            /* dedupe */
    {
        int x = g_drag.win_start.x + (g_drag.cur.x - g_drag.anchor.x);
        int y = g_drag.win_start.y + (g_drag.cur.y - g_drag.anchor.y);
        if (!SetWindowPos(g_drag.hwnd, NULL, x, y, 0, 0,
                          SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE))
            { DragReset(); return; }   /* UAC-elevated window, etc. */
    }
    g_drag.last_pos = g_drag.cur;
}

/* Physical press-down (Button 1 of a clickpad / pressure-pad, or the
 * synthetic left-button of a device without one). The grab must only start
 * from a physical press: taps only produce synthetic events and never grab.
 * Driven by the touchpad frames when the device reports Button 1, by the
 * mouse hook otherwise. */
static void DragButtonDown(POINT pt)
{
    DWORD now = GetTickCount();
    if (g_drag.state != DS_IDLE) {
        /* A second press right after the grab is a double click, not a
         * drag intent (the finger stays in contact through both clicks):
         * drop the grab and back off locking for one double-click time,
         * so the second release and any following movement stay normal.
         * Set no_lock_until AFTER DragReset, which mem00s g_drag. */
        if ((g_drag.state == DS_LOCKED || g_drag.state == DS_DRAGGING)
            && (int)(now - g_drag.lock_enter) < (int)GetDoubleClickTime()) {
            DragReset();
            g_drag.no_lock_until = now + (DWORD)GetDoubleClickTime();
        } else {
            DragReset();
        }
    }
    if ((int)(now - g_drag.no_lock_until) >= 0) {
        HWND t = GetAncestor(WindowFromPoint(pt), GA_ROOT);
        if (IsDraggableTarget(t)) {
            g_drag.state      = DS_PRESSED;
            g_drag.down_pos   = pt;
            g_drag.hwnd       = t;
            g_drag.down_until = now + DRAG_PRESS_MS;
        }
    }
}

static void DragButtonUp(POINT pt)
{
    if (g_drag.state == DS_PRESSED) {
        /* Press completed: grab the window. The anchor keeps the
         * pointer's position inside the window constant. */
        g_drag.state      = DS_LOCKED;
        g_drag.anchor     = pt;
        g_drag.lock_enter = GetTickCount();
        g_drag.lock_until = g_drag.lock_enter + DRAG_LOCK_MS;
        /* Finger-lift detection relies on the periodic timer (the
         * driver may not send a zero-contact frame on lift), so keep
         * it running for the whole grab. */
        SetTimer(g_hwnd, ID_DRAG_TIMER, DRAG_TIMER_MS, NULL);
    }
    /* DRAGGING: ignore the up — the finger still in contact keeps the
     * drag alive; lifting the finger ends it via the contact frames. */
}

/* Low-level mouse hook: observes left-button press/release and movement.
 * Never blocks or swallows events; only light state updates and a
 * PostMessage to the main thread, which performs the actual moves.
 * When the device reports Button 1, presses are driven by the touchpad
 * frames instead and the button branches here are skipped. */
static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode != HC_ACTION || !g_conf.DragLeftCorner)
        return CallNextHookEx(NULL, nCode, wParam, lParam);

    MSLLHOOKSTRUCT *ms = (MSLLHOOKSTRUCT*)lParam;

    switch (wParam) {
    case WM_LBUTTONDOWN:
        if (g_pinch.phys_capable != 1) DragButtonDown(ms->pt);
        break;

    case WM_MOUSEMOVE:
        if (g_drag.state == DS_PRESSED) {
            /* Holding the button and moving = classic drag (files, text
             * selection, scrollbars): abandon the grab, pass through. */
            if ((wParam & MK_LBUTTON) == 0
                || abs(ms->pt.x - g_drag.down_pos.x) > (int)g_conf.DragThreshold
                || abs(ms->pt.y - g_drag.down_pos.y) > (int)g_conf.DragThreshold)
                DragReset();
        } else if (g_drag.state == DS_LOCKED) {
            if (abs(ms->pt.x - g_drag.anchor.x) > (int)g_conf.DragThreshold
             || abs(ms->pt.y - g_drag.anchor.y) > (int)g_conf.DragThreshold) {
                g_drag.state       = DS_DRAGGING;
                g_drag.need_init   = 1;
                g_drag.cur         = ms->pt;
                g_drag.stale_until = GetTickCount() + DRAG_STALE_MS;
                g_drag.pending     = 1;
                PostMessage(g_hwnd, WM_APP_DRAG_MOVE, 0, 0);
            }
        } else if (g_drag.state == DS_DRAGGING) {
            g_drag.cur = ms->pt;
            if (!g_drag.pending) {              /* drop backlogged posts */
                g_drag.pending = 1;
                PostMessage(g_hwnd, WM_APP_DRAG_MOVE, 0, 0);
            }
        }
        break;

    case WM_LBUTTONUP:
        if (g_pinch.phys_capable != 1) DragButtonUp(ms->pt);
        break;

    case WM_RBUTTONDOWN:
        if (g_drag.state == DS_LOCKED || g_drag.state == DS_DRAGGING)
            DragReset();
        break;
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

/* ========================================================================
 * SECTION 6: Five-Finger Gesture Processing
 * ======================================================================== */

static void ProcessFiveFingerFrame(void)
{
    if (!g_pinch.five_enabled) return;
    if (g_pinch.five_count != 5) {
        if (g_pinch.five_baseline)
            tplog("5F:reset cnt=%u", (DWORD)g_pinch.five_count, 0,0,0,0);
        g_pinch.five_baseline = 0;
        g_state.mmi.Max.x = 0;   /* clear per-gesture zoom cap */
        g_state.mmi.Max.y = 0;
        /* Delay the unhook so injected gesture keys stay blocked for the
         * full suppression period; re-set on every frame, so the timer
         * restarts from the last finger contact. */
        if (g_keyhook)
            SetTimer(g_hwnd, ID_UNHOOK_TIMER, SUPPRESS_MS + 100, NULL);
        return;
    }

    if (!g_pinch.five_baseline) {
        g_state.mmi.Max.x = 0;   /* clear per-gesture zoom cap */
        g_state.mmi.Max.y = 0;
        BYTE k;
        for (k = 0; k < 5; k++) {
            g_pinch.five_y_start[k] = g_pinch.five_y[k];
            g_pinch.five_y_step[k]  = g_pinch.five_y[k];
        }
        g_pinch.five_baseline = 1;
        g_pinch.five_suppress_until = GetTickCount() + SUPPRESS_MS;

        GetCursorPos(&g_pinch.init_pt);
        {
            HWND hwnd_pt = WindowFromPoint(g_pinch.init_pt);
            g_pinch.init_hwnd = GetAncestor(hwnd_pt, GA_ROOT);
        }
        if (!g_pinch.init_hwnd || !IsWindow(g_pinch.init_hwnd)
            || g_pinch.init_hwnd == GetShellWindow()
            || g_pinch.init_hwnd == GetDesktopWindow()
            || !IsResizable(g_pinch.init_hwnd))
            { g_pinch.five_baseline = 0; return; }
        {
            TCHAR wclass[32];
            if (GetClassName(g_pinch.init_hwnd, wclass, 32)
                && (!lstrcmpi(wclass, TEXT("Progman"))
                 || !lstrcmpi(wclass, TEXT("WorkerW"))))
                { g_pinch.five_baseline = 0; return; }
        }
        tplog("5F:base y0=%d y4=%d hwnd=%X",
              (DWORD)(int)g_pinch.five_y[0],
              (DWORD)(int)g_pinch.five_y[4],
              (DWORD)(LPARAM)g_pinch.init_hwnd, 0, 0);
        /* Gesture confirmed: mount the keyboard hook now, so injected
         * system-gesture keys (Alt+F4, Win+Up, ...) get blocked before
         * the pinch movement starts. */
        EnsureKeyboardHook();
        return;
    }

    int thr = (int)g_conf.PinchThreshold;
    LONG f0_dy = g_pinch.five_y[0] - g_pinch.five_y_step[0];
    LONG others_dy = 0;
    { BYTE k; for (k = 1; k < 5; k++) others_dy += g_pinch.five_y[k] - g_pinch.five_y_step[k]; }
    others_dy /= 4;

    short wd = 0, spd = g_pinch.five_speed;

    if (f0_dy < -thr && others_dy > thr) {
        wd = -spd;
        tplog("5F:PINCH f0=%d oth=%d", (DWORD)(int)f0_dy, (DWORD)(int)others_dy, 0,0,0);
    }
    if (f0_dy > thr && others_dy < -thr) {
        wd = spd;
        tplog("5F:EXPAND f0=%d oth=%d", (DWORD)(int)f0_dy, (DWORD)(int)others_dy, 0,0,0);
    }
    if (wd == 0 && others_dy > -thr && others_dy < thr) {
        if (f0_dy < -thr) { wd = -spd; tplog("5F:SWIPEUP f0=%d", (DWORD)(int)f0_dy, 0,0,0,0); }
        else if (f0_dy > thr) { wd = spd; tplog("5F:SWIPEDN f0=%d", (DWORD)(int)f0_dy, 0,0,0,0); }
    }

    if (wd != 0) {
        g_pinch.five_suppress_until = GetTickCount() + SUPPRESS_MS;
        { BYTE k; for (k = 0; k < 5; k++) g_pinch.five_y_step[k] = g_pinch.five_y[k]; }
        if (g_pinch.init_hwnd && IsWindow(g_pinch.init_hwnd)
            && IsResizable(g_pinch.init_hwnd)) {
            g_state.hwnd   = g_pinch.init_hwnd;
            g_state.prevpt = g_pinch.init_pt;
        } else {
            g_pinch.five_baseline = 0;
            return;
        }
        /* Backlog guard: a slow target window's SetWindowPos blocks longer
         * than the report period, so WM_INPUT frames pile up in the queue.
         * Resizing on every backlogged frame is what made the original code
         * keep resizing long after the gesture ended on slow windows.
         * When the queue is backed up, parse this frame but skip the
         * resize — the next WM_INPUT applies the newest state instead. */
        if (!g_pinch.skip_zoom)
            ActionZoom(g_state.hwnd, wd, 0);
    }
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
    AppendMenuA(menu, MF_STRING | (g_conf.DragLeftCorner ? MF_CHECKED : MF_UNCHECKED),
                ID_TRAY_DRAG, "Drag Window After Press");
    AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuA(menu, MF_STRING, ID_TRAY_SETTINGS, "Settings...");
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
    if (!g_conf.FivePinchEnable) UnhookKeyboard();
    /* Raw input must stay on while either feature needs it. */
    EnableTouchpadRawInput(g_conf.FivePinchEnable || g_conf.DragLeftCorner);
    UpdateTrayIcon();
}

static void ToggleDrag(void)
{
    g_conf.DragLeftCorner = !g_conf.DragLeftCorner;
    if (!g_conf.DragLeftCorner) DragReset();
    EnableTouchpadRawInput(g_conf.FivePinchEnable || g_conf.DragLeftCorner);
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
    g_conf.ZoomFrac         = (UCHAR)GetPrivateProfileIntA("General", "ZoomFrac", 40, inipath);
    g_conf.ZoomFracShift    = (UCHAR)GetPrivateProfileIntA("General", "ZoomFracShift", 64, inipath);
    g_conf.CenterFraction   = (UCHAR)GetPrivateProfileIntA("General", "CenterFraction", 24, inipath);
    g_conf.SidesFraction    = (UCHAR)GetPrivateProfileIntA("General", "SidesFraction", 255, inipath);
    g_conf.SnapThreshold    = (UCHAR)GetPrivateProfileIntA("General", "SnapThreshold", 20, inipath);
    g_conf.AutoSnap         = (UCHAR)GetPrivateProfileIntA("General", "AutoSnap", 0, inipath);
    g_conf.ResizeAll        = (UCHAR)GetPrivateProfileIntA("General", "ResizeAll", 1, inipath);
    g_conf.IgnoreMinMaxInfo = (UCHAR)GetPrivateProfileIntA("General", "IgnoreMinMaxInfo", 0, inipath);
    g_conf.SnapGap          = GetPrivateProfileIntA("General", "SnapGap", 0, inipath);
    g_conf.PinchThreshold   = (UCHAR)GetPrivateProfileIntA("General", "PinchThreshold", 25, inipath);
    g_conf.DragLeftCorner   = (UCHAR)GetPrivateProfileIntA("General", "DragLeftCorner", 1, inipath);
    g_conf.DragThreshold    = (UCHAR)GetPrivateProfileIntA("General", "DragThreshold", 10, inipath);
    g_conf.DragReleaseDelay = GetPrivateProfileIntA("General", "DragReleaseDelay", 800, inipath);

    if (g_conf.CenterFraction > 100) g_conf.CenterFraction = 24;
    if (g_conf.SidesFraction == 255) g_conf.SidesFraction = g_conf.CenterFraction;
    if (g_conf.ZoomFrac < 2)  g_conf.ZoomFrac = 40;
    if (g_conf.ZoomFracShift < 2) g_conf.ZoomFracShift = 64;
    if (g_conf.FivePinchSpeed < 60)  g_conf.FivePinchSpeed = 60;
    if (g_conf.FivePinchSpeed > 1200) g_conf.FivePinchSpeed = 1200;
    if (g_conf.PinchThreshold < 10)  g_conf.PinchThreshold = 10;
    if (g_conf.PinchThreshold > 80)  g_conf.PinchThreshold = 80;
    if (g_conf.DragThreshold < 1)  g_conf.DragThreshold = 10;
    if (g_conf.DragThreshold > 50) g_conf.DragThreshold = 50;
    if (g_conf.DragReleaseDelay < 200)    g_conf.DragReleaseDelay = 800;
    if (g_conf.DragReleaseDelay > 5000)   g_conf.DragReleaseDelay = 5000;

    g_pinch.five_enabled = g_conf.FivePinchEnable;
    g_pinch.five_speed   = (short)g_conf.FivePinchSpeed;
}

/* --- Auto-start helpers (registry) --- */

static int IsAutoStartEnabled(void)
{
    HKEY hKey;
    LONG r;
    r = RegOpenKeyExA(HKEY_CURRENT_USER,
        "Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, KEY_READ, &hKey);
    if (r != ERROR_SUCCESS) return 0;
    r = RegQueryValueExA(hKey, "WindowPinch", NULL, NULL, NULL, NULL);
    RegCloseKey(hKey);
    return (r == ERROR_SUCCESS);
}

static void SetAutoStart(int enable)
{
    HKEY hKey;
    LONG r;
    char path[MAX_PATH];
    r = RegOpenKeyExA(HKEY_CURRENT_USER,
        "Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, KEY_SET_VALUE, &hKey);
    if (r != ERROR_SUCCESS) return;
    if (enable) {
        GetModuleFileNameA(NULL, path, sizeof(path));
        RegSetValueExA(hKey, "WindowPinch", 0, REG_SZ,
            (const BYTE*)path, lstrlenA(path) + 1);
    } else {
        RegDeleteValueA(hKey, "WindowPinch");
    }
    RegCloseKey(hKey);
}

/* --- Write config to INI --- */

static void WriteConfig(const char *inipath)
{
    char buf[16];
    wsprintfA(buf, "%u", g_conf.FivePinchEnable);
    WritePrivateProfileStringA("General", "FivePinchEnable", buf, inipath);
    wsprintfA(buf, "%u", g_conf.FivePinchSpeed);
    WritePrivateProfileStringA("General", "FivePinchSpeed", buf, inipath);
    wsprintfA(buf, "%u", g_conf.ZoomFrac);
    WritePrivateProfileStringA("General", "ZoomFrac", buf, inipath);
    wsprintfA(buf, "%u", g_conf.ZoomFracShift);
    WritePrivateProfileStringA("General", "ZoomFracShift", buf, inipath);
    wsprintfA(buf, "%u", g_conf.CenterFraction);
    WritePrivateProfileStringA("General", "CenterFraction", buf, inipath);
    wsprintfA(buf, "%u", g_conf.SidesFraction);
    WritePrivateProfileStringA("General", "SidesFraction", buf, inipath);
    wsprintfA(buf, "%u", g_conf.SnapThreshold);
    WritePrivateProfileStringA("General", "SnapThreshold", buf, inipath);
    wsprintfA(buf, "%u", g_conf.AutoSnap);
    WritePrivateProfileStringA("General", "AutoSnap", buf, inipath);
    wsprintfA(buf, "%u", g_conf.ResizeAll);
    WritePrivateProfileStringA("General", "ResizeAll", buf, inipath);
    wsprintfA(buf, "%u", g_conf.IgnoreMinMaxInfo);
    WritePrivateProfileStringA("General", "IgnoreMinMaxInfo", buf, inipath);
    wsprintfA(buf, "%d", g_conf.SnapGap);
    WritePrivateProfileStringA("General", "SnapGap", buf, inipath);
    wsprintfA(buf, "%u", g_conf.PinchThreshold);
    WritePrivateProfileStringA("General", "PinchThreshold", buf, inipath);
    wsprintfA(buf, "%u", g_conf.DragLeftCorner);
    WritePrivateProfileStringA("General", "DragLeftCorner", buf, inipath);
    wsprintfA(buf, "%u", g_conf.DragThreshold);
    WritePrivateProfileStringA("General", "DragThreshold", buf, inipath);
    wsprintfA(buf, "%u", g_conf.DragReleaseDelay);
    WritePrivateProfileStringA("General", "DragReleaseDelay", buf, inipath);
}

/* --- Settings Dialog Procedure --- */

static INT_PTR CALLBACK SettingsDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_INITDIALOG: {
        SetDlgItemInt(hwnd, IDC_ZOOM_FRAC, g_conf.ZoomFrac, FALSE);
        SetDlgItemInt(hwnd, IDC_ZOOM_FRAC_SFT, g_conf.ZoomFracShift, FALSE);
        SetDlgItemInt(hwnd, IDC_DRAG_DELAY, g_conf.DragReleaseDelay, FALSE);
        CheckDlgButton(hwnd, IDC_AUTOSTART,
            IsAutoStartEnabled() ? BST_CHECKED : BST_UNCHECKED);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDOK: { /* Save */
            BOOL ok;
            UINT zf, zfs, ddl;
            char inipath[MAX_PATH];
            zf = GetDlgItemInt(hwnd, IDC_ZOOM_FRAC, &ok, FALSE);
            if (!ok || zf < 2) zf = 2;
            if (zf > 200) zf = 200;
            zfs = GetDlgItemInt(hwnd, IDC_ZOOM_FRAC_SFT, &ok, FALSE);
            if (!ok || zfs < 2) zfs = 2;
            if (zfs > 200) zfs = 200;
            g_conf.ZoomFrac = (UCHAR)zf;
            g_conf.ZoomFracShift = (UCHAR)zfs;
            ddl = GetDlgItemInt(hwnd, IDC_DRAG_DELAY, &ok, FALSE);
            if (!ok || ddl < 200) ddl = 800;
            if (ddl > 5000) ddl = 5000;
            g_conf.DragReleaseDelay = (USHORT)ddl;
            SetAutoStart(
                IsDlgButtonChecked(hwnd, IDC_AUTOSTART) == BST_CHECKED);
            GetIniPath(inipath, sizeof(inipath));
            WriteConfig(inipath);
            EndDialog(hwnd, IDOK);
            return TRUE;
        }
        case IDCANCEL: /* Cancel */
            EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    case WM_CLOSE:
        EndDialog(hwnd, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static void OpenSettings(HWND hwnd_parent)
{
    DialogBoxParamA(g_hinst, MAKEINTRESOURCEA(IDD_SETTINGS),
        hwnd_parent, SettingsDlgProc, 0);
}

/* ========================================================================
 * SECTION 9: Window Procedure & Entry Point
 * ======================================================================== */

/* Low-level keyboard hook: block injected / Win keys during pinch
 * suppression. Identical to AltSnap's suppression in hooks.c:2890-2902.
 * Mounted only while a pinch is active (see EnsureKeyboardHook). */
static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam)
{
    if (nCode != HC_ACTION)
        return CallNextHookEx(NULL, nCode, wParam, lParam);

    if (g_pinch.five_suppress_until) {
        if ((int)(GetTickCount() - g_pinch.five_suppress_until) < 0) {
            KBDLLHOOKSTRUCT *kbh = (KBDLLHOOKSTRUCT*)lParam;
            if ((kbh->flags & LLKHF_INJECTED)
                || kbh->vkCode == VK_LWIN || kbh->vkCode == VK_RWIN)
                return 1;  /* block injected + Win key events */
        } else {
            g_pinch.five_suppress_until = 0;
            /* Suppression expired: drop the hook too (fallback in case
             * the delayed unhook timer never fired). */
            UnhookKeyboard();
        }
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    /* Handle WM_INPUT before the switch. Also feeds the press-and-drag
     * contact tracking (raw input must stay on if either feature is on). */
    if (msg == WM_INPUT) {
        if (g_pinch.active && (g_conf.FivePinchEnable || g_conf.DragLeftCorner)) {
            UINT ds = 0;
            if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, NULL, &ds,
                               sizeof(RAWINPUTHEADER)) == 0 && ds > 0 && ds <= 256) {
                BYTE buf[256];
                if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, buf,
                                    &ds, sizeof(RAWINPUTHEADER)) == ds) {
                    RAWINPUT *raw = (RAWINPUT*)buf;
                    if (raw->header.dwType == RIM_TYPEHID) {
                        {
                            static HANDLE _log_dev;
                            if (raw->header.hDevice != _log_dev) {
                                _log_dev = raw->header.hDevice;
                                tplog("hid: dev=%08x",
                                    (DWORD)(ULONG_PTR)raw->header.hDevice,
                                    0, 0, 0, 0);
                            }
                        }
                        ParseTouchpadHIDReport(raw->data.hid.bRawData,
                            raw->data.hid.dwSizeHid, raw->header.hDevice);
                        if (g_pinch.five_count >= 5)
                            g_pinch.five_suppress_until = GetTickCount() + SUPPRESS_MS;
                        /* Contact tracking for press-and-drag: a contact
                         * frame means a finger is down; the zero-contact
                         * frame the driver sends on lift releases a grab. */
                        if (g_pinch.five_count >= 1)
                            g_pinch.last_contact = GetTickCount();
                        else if (g_drag.state != DS_IDLE)
                            DragUp();   /* finger lifted: release the grab */
                        /* Physical press drives the grab directly when the
                         * device reports it: Button 1 if present, otherwise
                         * Tip Pressure above a quarter of its range. A tap
                         * never sets either, so a tap never grabs. The
                         * pointer position at press/release equals the
                         * contact position (the driver tracks the pointer
                         * with the contact). */
                        {
                            int pressing = -1;
                            if (g_pinch.phys_capable == 1)
                                pressing = g_pinch.phys_btn;
                            else if (g_pinch.press_capable == 1
                                     && g_pinch.phys_press >= 0)
                                pressing = (g_pinch.phys_press
                                            > g_pinch.press_max / 4);
                            if (pressing >= 0
                                && pressing != g_pinch.phys_prev) {
                                g_pinch.phys_prev = (UCHAR)pressing;
                                POINT pt;
                                if (GetPhysicalCursorPos(&pt)) {
                                    tplog("hid: edge=%d btn=%d prs=%d",
                                        pressing, g_pinch.phys_btn,
                                        g_pinch.phys_press, 0, 0);
                                    if (pressing) DragButtonDown(pt);
                                    else          DragButtonUp(pt);
                                }
                            }
                        }
                        {
                            static DWORD _log_tick;
                            if ((int)(GetTickCount() - _log_tick) > 300) {
                                _log_tick = GetTickCount();
                                tplog("hid: cnt=%u btn=%d prs=%d",
                                    g_pinch.five_count, g_pinch.phys_btn,
                                    g_pinch.phys_press, 0, 0);
                            }
                        }
                        /* Backlog detection: if more WM_INPUTs are already
                         * queued (a slow target window is still busy inside
                         * our SetWindowPos), let ProcessFiveFingerFrame skip
                         * this frame's resize — the next frame applies the
                         * newest state. Without this, the queued frames would
                         * keep resizing after the gesture ends. */
                        {
                            MSG m;
                            g_pinch.skip_zoom = PeekMessageA(&m, NULL, 0, 0,
                                PM_NOREMOVE) && m.message == WM_INPUT;
                        }
                        ProcessFiveFingerFrame();
                        DragTick();   /* drag timeouts while contact flows */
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
    case WM_TIMER:
        if ((UINT_PTR)wParam == ID_UNHOOK_TIMER) {
            UnhookKeyboard();
            return 0;
        }
        if ((UINT_PTR)wParam == ID_DRAG_TIMER) {
            DragTick();   /* contact expiry releases the grab on finger lift */
            return 0;
        }
        break;
    case WM_DESTROY:
        RemoveTray();
        PostQuitMessage(0);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case ID_TRAY_TOGGLE:   TogglePinch(); break;
        case ID_TRAY_DRAG:     ToggleDrag(); break;
        case ID_TRAY_SETTINGS: OpenSettings(hwnd); break;
        case ID_TRAY_EXIT:     DestroyWindow(hwnd); break;
        }
        return 0;
    case WM_APP_DRAG_MOVE:
        DragMove();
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

    /* Per-monitor DPI aware v2 (Win10 1703+); ignore failure on older
     * systems. Without this, on non-100% displays GetWindowRect returns
     * virtualized coordinates while SetWindowPos uses physical ones, so
     * zoom ratios and speeds would be wrong. Must run before any window. */
    {
        HMODULE h = LoadLibraryA("user32.dll");
        BOOL (WINAPI *fn)(HANDLE);
        if (h) {
            fn = (void*)GetProcAddress(h, "SetProcessDpiAwarenessContext");
            if (fn) fn((HANDLE)-4);   /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
        }
    }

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

    /* The keyboard hook is mounted on demand while a pinch is active
     * (see EnsureKeyboardHook), so it never wakes this process when idle.
     * The mouse hook stays resident: press-and-drag must observe every
     * left-button press wherever it happens (its callback returns quickly
     * when the feature is off). */
    if (g_conf.FivePinchEnable || g_conf.DragLeftCorner)
        EnableTouchpadRawInput(1);
    g_mousehook = SetWindowsHookExA(WH_MOUSE_LL, LowLevelMouseProc, g_hinst, 0);

    while (GetMessage(&msg, NULL, 0, 0))
        DispatchMessage(&msg);

    UnhookKeyboard();
    if (g_mousehook) {
        UnhookWindowsHookEx(g_mousehook);
        g_mousehook = NULL;
    }
    EnableTouchpadRawInput(0);
}

