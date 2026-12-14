#pragma once

#define IDI_MAIN                    101
#define IDD_ON_CLOSE                102

// Close dialog controls
#define IDC_CLOSE_DESC              1001
#define IDC_CLOSE_STATUS            1002
#define IDC_CLOSE_PROGRESS          1003
#define IDC_BTN_SKIP_CLOSE          1004
#define IDT_CLOSE_TIMER             1005

// Main window timers
#define IDT_CORRELATE_TIMER         1101
#define IDT_STATUS_TIMER            1102

// Main window controls
#define IDC_BTN_TAB_MONITOR         2001
#define IDC_BTN_TAB_PROBER          2002
#define IDC_BTN_PAUSE               2003
#define IDC_BTN_CLEAR               2004
#define IDC_BTN_REHOOK              2005
#define IDC_CHK_TOPMOST             2006
#define IDC_STATIC_PRIV             2007
#define IDC_BTN_ELEVATE             2008
#define IDC_BTN_ABOUT               2009

// System menu custom commands (must be < 0xF000 with low 4 bits clear)
#define IDM_SYS_ABOUT               0x00F0

#define IDC_STATIC_FILTER           2010
#define IDC_EDIT_FILTER             2011
#define IDC_BTN_CLEAR_FILTER        2012
#define IDC_BTN_EXPORT_CSV          2013
#define IDC_STATIC_ENGINE           2014

#define IDC_LIST_MONITOR            2020
#define IDC_STATUSBAR               2021

// Prober view controls
#define IDC_PROBER_PANEL            2100
#define IDC_PRB_CHK_CTRL            2101
#define IDC_PRB_CHK_ALT             2102
#define IDC_PRB_CHK_SHIFT           2103
#define IDC_PRB_CHK_WIN             2104
#define IDC_PRB_COMBO_KEY           2105
#define IDC_PRB_BTN_SINGLE          2106
#define IDC_PRB_STATIC_SINGLE_RES   2107

#define IDC_PRB_GRP_ALT             2110
#define IDC_PRB_GRP_CTRL_ALT        2111
#define IDC_PRB_GRP_CTRL_SHIFT      2112
#define IDC_PRB_GRP_ALT_SHIFT       2113
#define IDC_PRB_GRP_WIN_SHIFT       2114
#define IDC_PRB_GRP_FUNC            2115
#define IDC_PRB_GRP_SPECIAL         2116
#define IDC_PRB_COMBO_FILTER        2117
#define IDC_PRB_BTN_SCAN            2118
#define IDC_PRB_STATIC_SUMMARY      2119
#define IDC_PRB_LIST                2120

// Monitor context menu commands
#define IDM_CTX_OPEN_LOCATION       3001
#define IDM_CTX_COPY_PATH           3002
#define IDM_CTX_COPY_ROW            3003
#define IDM_CTX_COPY_HOTKEY         3004
#define IDM_CTX_COPY_PID            3005
#define IDM_CTX_PROBE_HOTKEY        3006
#define IDM_CTX_CLEAR_ALL           3007

// Prober context menu commands
#define IDM_PRB_COPY_HOTKEY         3101
#define IDM_PRB_SUGGEST_FREE        3102
#define IDM_PRB_COPY_ALL_FREE       3103
#define IDM_PRB_COPY_ALL_OCCUPIED   3104
