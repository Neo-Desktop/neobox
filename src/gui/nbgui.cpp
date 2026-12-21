/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbgui.cpp - The window mode of neobox (refer to nbgui.h).
 *
 * The window has these parts:
 *   - A strip at the top with the options of the applet, a Run button
 *     and a Stop button.
 *   - A list with columns (for an applet with CSV output), or a text
 *     box (for the other applets).
 *   - A status bar with the run state, the number of rows and the last
 *     error message.
 *
 * The window runs "neobox.exe APPLET [-c] OPTIONS" as a child process.
 * Threads read the output of the child through pipes and send it to the
 * window in WM_NB_OUTPUT messages. When the child stops, a thread sends
 * WM_NB_DONE.
 *
 * This file uses clang-retro MFC (ANSI build), and compiles with C++
 * exceptions and RTTI, as MFC needs. It uses only ANSI ("A") Windows
 * functions, so that it operates on Windows 95 and later.
 */
#include <afxwin.h>
#include <afxcmn.h>
#include <afxdlgs.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gui/nbgui.h"
#include "lib/nbutil.h"

#ifndef NEOBOX_VERSION
#define NEOBOX_VERSION "0"
#endif

/* Flags of an applet in the window mode. */
#define NB_GUI_CSV 0x01    /* The applet writes CSV with -c: show a list. */
#define NB_GUI_MANUAL 0x02 /* Do not run without options: wait for Run. */

/* The window mode data of one applet. */
struct nb_gui_app {
    const char *name; /* The applet name. */
    unsigned flags;   /* NB_GUI_* flags. */
};

/*
 * The applets with special window mode flags. The other applets show
 * text and run when the window opens.
 */
static const struct nb_gui_app nb_gui_apps[] = {
    {"accesschk", NB_GUI_MANUAL},
    {"accessenum", NB_GUI_CSV | NB_GUI_MANUAL},
    {"activity", NB_GUI_CSV},
    {"adexplorer", NB_GUI_CSV},
    {"appcrash", NB_GUI_CSV},
    {"aria2c", NB_GUI_MANUAL},
    {"arp", NB_GUI_CSV},
    {"assoc", NB_GUI_CSV},
    {"autoruns", NB_GUI_CSV},
    {"awake", NB_GUI_MANUAL},
    {"bginfo", NB_GUI_CSV},
    {"bluetooth", NB_GUI_CSV},
    {"bsod", NB_GUI_CSV},
    {"bwtest", NB_GUI_MANUAL},
    {"cat", NB_GUI_MANUAL},
    {"clipboard", NB_GUI_CSV},
    {"cnf", NB_GUI_MANUAL},
    {"colorpick", NB_GUI_MANUAL},
    {"contig", NB_GUI_MANUAL},
    {"cpustres", NB_GUI_MANUAL},
    {"dd", NB_GUI_MANUAL},
    {"desktops", NB_GUI_CSV},
    {"devices", NB_GUI_CSV},
    {"dig", NB_GUI_MANUAL},
    {"disk2vhd", NB_GUI_MANUAL},
    {"diskmap", NB_GUI_MANUAL},
    {"dnscache", NB_GUI_CSV},
    {"dnsquery", NB_GUI_MANUAL},
    {"drivers", NB_GUI_CSV},
    {"drives", NB_GUI_CSV},
    {"du", NB_GUI_CSV | NB_GUI_MANUAL},
    {"efsdump", NB_GUI_MANUAL},
    {"envvars", NB_GUI_CSV},
    {"events", NB_GUI_CSV},
    {"exec", NB_GUI_MANUAL},
    {"executed", NB_GUI_CSV},
    {"exports", NB_GUI_CSV | NB_GUI_MANUAL},
    {"findfiles", NB_GUI_CSV | NB_GUI_MANUAL},
    {"findlinks", NB_GUI_MANUAL},
    {"folders", NB_GUI_CSV},
    {"fonts", NB_GUI_CSV},
    {"gdiview", NB_GUI_CSV},
    {"hashfiles", NB_GUI_CSV | NB_GUI_MANUAL},
    {"heaps", NB_GUI_CSV | NB_GUI_MANUAL},
    {"hex2dec", NB_GUI_MANUAL},
    {"hosts", NB_GUI_CSV},
    {"imgresize", NB_GUI_MANUAL},
    {"junction", NB_GUI_MANUAL},
    {"keymap", NB_GUI_MANUAL},
    {"kill", NB_GUI_MANUAL},
    {"kmon", NB_GUI_CSV | NB_GUI_MANUAL},
    {"lnkinfo", NB_GUI_CSV | NB_GUI_MANUAL},
    {"loadorder", NB_GUI_CSV},
    {"locksmith", NB_GUI_MANUAL},
    {"logonsessions", NB_GUI_CSV},
    {"lsblk", NB_GUI_CSV},
    {"lspci", NB_GUI_CSV},
    {"lsusb", NB_GUI_CSV},
    {"monitors", NB_GUI_CSV},
    {"movefile", NB_GUI_MANUAL},
    {"nc", NB_GUI_MANUAL},
    {"netfile", NB_GUI_MANUAL},
    {"netif", NB_GUI_CSV},
    {"netlog", NB_GUI_CSV | NB_GUI_MANUAL},
    {"netres", NB_GUI_CSV},
    {"newplus", NB_GUI_MANUAL},
    {"notmyfault", NB_GUI_MANUAL},
    {"opensave", NB_GUI_CSV},
    {"passwd", NB_GUI_MANUAL},
    {"paste", NB_GUI_MANUAL},
    {"ping", NB_GUI_MANUAL},
    {"pinginfo", NB_GUI_CSV | NB_GUI_MANUAL},
    {"ports", NB_GUI_CSV},
    {"powerdisplay", NB_GUI_CSV},
    {"procdump", NB_GUI_MANUAL},
    {"recent", NB_GUI_CSV},
    {"regdelnull", NB_GUI_MANUAL},
    {"regfind", NB_GUI_CSV | NB_GUI_MANUAL},
    {"regjump", NB_GUI_MANUAL},
    {"regpreview", NB_GUI_MANUAL},
    {"regsnap", NB_GUI_CSV | NB_GUI_MANUAL},
    {"rename", NB_GUI_MANUAL},
    {"resources", NB_GUI_CSV | NB_GUI_MANUAL},
    {"routes", NB_GUI_CSV},
    {"ru", NB_GUI_CSV | NB_GUI_MANUAL},
    {"sdelete", NB_GUI_MANUAL},
    {"sensors", NB_GUI_CSV},
    {"shares", NB_GUI_CSV},
    {"shellext", NB_GUI_CSV},
    {"shutdown", NB_GUI_MANUAL},
    {"sigcheck", NB_GUI_CSV | NB_GUI_MANUAL},
    {"smart", NB_GUI_CSV},
    {"sound", NB_GUI_CSV},
    {"streams", NB_GUI_MANUAL},
    {"strings", NB_GUI_MANUAL},
    {"suspend", NB_GUI_MANUAL},
    {"sync", NB_GUI_MANUAL},
    {"systray", NB_GUI_CSV},
    {"testlimit", NB_GUI_MANUAL},
    {"top", NB_GUI_MANUAL},
    {"turnedon", NB_GUI_CSV},
    {"uninstall", NB_GUI_CSV},
    {"updates", NB_GUI_CSV},
    {"usbview", NB_GUI_CSV},
    {"vmmap", NB_GUI_CSV | NB_GUI_MANUAL},
    {"volumeid", NB_GUI_CSV},
    {"wakeonlan", NB_GUI_MANUAL},
    {"watch", NB_GUI_MANUAL},
    {"watchdir", NB_GUI_CSV | NB_GUI_MANUAL},
    {"wget", NB_GUI_MANUAL},
    {"which", NB_GUI_MANUAL},
    {"whois", NB_GUI_MANUAL},
    {"wifi", NB_GUI_CSV},
    {"wincmd", NB_GUI_MANUAL},
    {"windows", NB_GUI_CSV},
    {"wmi", NB_GUI_CSV | NB_GUI_MANUAL},
    {"workspaces", NB_GUI_MANUAL},
    {"zones", NB_GUI_MANUAL},
};

/* Window messages from the reader threads to the window. */
#define WM_NB_OUTPUT (WM_APP + 1) /* wParam: stream, lParam: struct nb_chunk *. */
#define WM_NB_DONE (WM_APP + 2)   /* wParam: exit code of the child. */

/* The streams of the child. */
#define NB_STREAM_OUT 1
#define NB_STREAM_ERR 2

/* Command and control IDs. */
#define ID_NB_RUN 0x8101
#define ID_NB_STOP 0x8102
#define ID_NB_SAVE 0x8103
#define ID_NB_EXIT 0x8104
#define ID_NB_COPY 0x8105
#define ID_NB_SELALL 0x8106
#define ID_NB_FIND 0x8107
#define ID_NB_FINDNEXT 0x8108
#define ID_NB_ABOUT 0x8109
#define ID_NB_LABEL 0x0101
#define ID_NB_OPTIONS 0x0102
#define ID_NB_RUNBTN 0x0103
#define ID_NB_STOPBTN 0x0104
#define ID_NB_LIST 0x0105
#define ID_NB_TEXT 0x0106
#define ID_NB_STATUS 0x0107

/* The timer of the self test, and its time in milliseconds. */
#define NB_SELFTEST_TIMER 1
#define NB_SELFTEST_MS 60000

/*
 * On Windows 9x, a multiline edit control holds at most 64 KB. The
 * text view removes the oldest lines when the text gets longer than
 * NB_TEXT_MAX_9X.
 */
#define NB_TEXT_MAX_9X 60000
#define NB_TEXT_KEEP_9X 45000

/* A block of output from a reader thread. */
struct nb_chunk {
    DWORD len;   /* Number of bytes in data. */
    char data[1]; /* The bytes (len bytes, no final NUL). */
};

/* The data of one reader thread. */
struct nb_reader {
    HWND hwnd;      /* The window that gets the output. */
    HANDLE pipe;    /* The read end of the pipe. */
    int stream;     /* NB_STREAM_OUT or NB_STREAM_ERR. */
    HANDLE other;   /* Another reader thread to wait for, or NULL. */
    HANDLE process; /* The child process, if this thread sends WM_NB_DONE. */
};

/* The start data of the window, from nb_gui_main. */
static const struct nb_applet *g_applet;
static int g_argc;
static char **g_argv;
static BOOL g_selftest;
static int g_exit;

/*
 * Returns the window mode flags of the applet with the given name.
 */
static unsigned nb_gui_flags(const char *name)
{
    size_t i;

    for (i = 0; i < sizeof nb_gui_apps / sizeof nb_gui_apps[0]; i++) {
        if (lstrcmpiA(nb_gui_apps[i].name, name) == 0)
            return nb_gui_apps[i].flags;
    }
    return 0;
}

/*
 * Appends one argument to a command line. Puts the argument in double
 * quotes if it contains a space, a tab or a quote, or if it is empty.
 * Uses the quoting rules of the C library of Windows.
 */
static void nb_gui_append_arg(CString &cmd, const char *arg)
{
    const char *p;
    int slashes = 0;

    if (!cmd.IsEmpty())
        cmd += ' ';
    if (*arg != '\0' && strpbrk(arg, " \t\"") == NULL) {
        cmd += arg;
        return;
    }
    cmd += '"';
    for (p = arg; *p != '\0'; p++) {
        if (*p == '\\') {
            slashes++;
        } else if (*p == '"') {
            while (slashes-- > 0)
                cmd += '\\';
            cmd += "\\\"";
            slashes = 0;
            continue;
        } else {
            slashes = 0;
        }
        cmd += *p;
    }
    while (slashes-- > 0)
        cmd += '\\';
    cmd += '"';
}

/*
 * Reads from one pipe of the child until the pipe closes, and sends
 * each block to the window. The thread that has a process handle then
 * waits for the other reader and for the child, and sends WM_NB_DONE.
 * Frees the nb_reader data.
 */
static DWORD WINAPI nb_gui_reader(LPVOID param)
{
    struct nb_reader *r = (struct nb_reader *)param;
    char buf[4096];
    DWORD got, code = 0;

    while (ReadFile(r->pipe, buf, sizeof buf, &got, NULL) && got > 0) {
        struct nb_chunk *c =
            (struct nb_chunk *)HeapAlloc(GetProcessHeap(), 0, sizeof(struct nb_chunk) + got);
        if (c == NULL)
            continue;
        c->len = got;
        memcpy(c->data, buf, got);
        if (!PostMessageA(r->hwnd, WM_NB_OUTPUT, (WPARAM)r->stream, (LPARAM)c))
            HeapFree(GetProcessHeap(), 0, c);
    }
    CloseHandle(r->pipe);
    if (r->process != NULL) {
        if (r->other != NULL)
            WaitForSingleObject(r->other, INFINITE);
        WaitForSingleObject(r->process, INFINITE);
        GetExitCodeProcess(r->process, &code);
        PostMessageA(r->hwnd, WM_NB_DONE, (WPARAM)code, 0);
    }
    HeapFree(GetProcessHeap(), 0, r);
    return 0;
}

/*
 * Makes a pipe. The write end can go to a child process. The read end
 * stays in this process. Returns FALSE on failure.
 */
static BOOL nb_gui_pipe(HANDLE *read_end, HANDLE *write_end)
{
    SECURITY_ATTRIBUTES sa;
    HANDLE r;

    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&r, write_end, &sa, 0))
        return FALSE;
    /* SetHandleInformation is not on Windows 9x. A copy without the
     * inherit flag does the same. */
    if (!DuplicateHandle(GetCurrentProcess(), r, GetCurrentProcess(), read_end, 0, FALSE,
                         DUPLICATE_SAME_ACCESS)) {
        CloseHandle(r);
        CloseHandle(*write_end);
        return FALSE;
    }
    CloseHandle(r);
    return TRUE;
}

/*
 * Parses one CSV record into fields. A field can be in double quotes;
 * then two quotes are one quote, and commas are part of the field.
 */
static void nb_gui_csv_fields(const char *rec, int len, CStringArray &out)
{
    CString field;
    BOOL quoted = FALSE;
    int i;

    out.RemoveAll();
    for (i = 0; i < len; i++) {
        char ch = rec[i];
        if (quoted) {
            if (ch == '"' && i + 1 < len && rec[i + 1] == '"') {
                field += '"';
                i++;
            } else if (ch == '"') {
                quoted = FALSE;
            } else {
                field += ch;
            }
        } else if (ch == '"') {
            quoted = TRUE;
        } else if (ch == ',') {
            out.Add(field);
            field.Empty();
        } else {
            field += ch;
        }
    }
    out.Add(field);
}

/*
 * Returns TRUE if the text is a number, and sets *value. The text can
 * have a sign, digit group commas, a decimal point and spaces at the
 * start and the end.
 */
static BOOL nb_gui_number(const char *text, double *value)
{
    char buf[64];
    char *end;
    int n = 0;

    while (*text == ' ')
        text++;
    if (*text == '\0')
        return FALSE;
    for (; *text != '\0' && n < (int)sizeof buf - 1; text++) {
        if (*text != ',')
            buf[n++] = *text;
    }
    while (n > 0 && buf[n - 1] == ' ')
        n--;
    buf[n] = '\0';
    if (n == 0 || *text != '\0')
        return FALSE;
    *value = strtod(buf, &end);
    return *end == '\0';
}

/*
 * Writes a text to a file. Returns FALSE on failure.
 */
static BOOL nb_gui_write(HANDLE h, const char *text, DWORD len)
{
    DWORD written;

    return WriteFile(h, text, len, &written, NULL) && written == len;
}

/*
 * Puts a text on the clipboard in the CF_TEXT format. Returns FALSE on
 * failure.
 */
static BOOL nb_gui_clipboard(HWND owner, const CString &text)
{
    HGLOBAL mem;
    char *p;

    mem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)text.GetLength() + 1);
    if (mem == NULL)
        return FALSE;
    p = (char *)GlobalLock(mem);
    memcpy(p, (LPCSTR)text, (size_t)text.GetLength() + 1);
    GlobalUnlock(mem);
    if (!OpenClipboard(owner)) {
        GlobalFree(mem);
        return FALSE;
    }
    EmptyClipboard();
    if (SetClipboardData(CF_TEXT, mem) == NULL) {
        CloseClipboard();
        GlobalFree(mem);
        return FALSE;
    }
    CloseClipboard();
    return TRUE;
}

/*
 * Returns a copy of the text in lowercase if match_case is FALSE.
 * Otherwise returns the text without a change.
 */
static CString nb_gui_fold(const CString &text, BOOL match_case)
{
    CString s(text);

    if (!match_case)
        s.MakeLower();
    return s;
}

/* The main window of the window mode. */
class CNbFrame : public CFrameWnd {
public:
    CNbFrame();
    virtual ~CNbFrame();
    virtual BOOL PreCreateWindow(CREATESTRUCT &cs);
    virtual BOOL PreTranslateMessage(MSG *msg);
    virtual void RecalcLayout(BOOL notify = TRUE);

protected:
    afx_msg int OnCreate(LPCREATESTRUCT cs);
    afx_msg void OnClose();
    afx_msg void OnSetFocus(CWnd *old);
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg LRESULT OnOutput(WPARAM wparam, LPARAM lparam);
    afx_msg LRESULT OnDone(WPARAM wparam, LPARAM lparam);
    afx_msg LRESULT OnFindMessage(WPARAM wparam, LPARAM lparam);
    afx_msg void OnRun();
    afx_msg void OnStop();
    afx_msg void OnSave();
    afx_msg void OnExit();
    afx_msg void OnCopy();
    afx_msg void OnSelectAll();
    afx_msg void OnFind();
    afx_msg void OnFindNext();
    afx_msg void OnAbout();
    afx_msg void OnUpdateRun(CCmdUI *ui);
    afx_msg void OnUpdateStop(CCmdUI *ui);
    afx_msg void OnColumnClick(NMHDR *hdr, LRESULT *result);
    DECLARE_MESSAGE_MAP()

private:
    void MakeMenu();
    void SetRunning(BOOL running);
    void Status(int part, const char *text);
    void ClearOutput();
    void AddText(const char *data, DWORD len);
    void AddCsv(const char *data, DWORD len, BOOL flush);
    void AddRecord(const char *rec, int len);
    void AddError(const char *data, DWORD len);
    void ShowCount();
    void SaveFile(const char *path);
    void FindInList();
    void FindInText();
    void FreeRows();
    void StopChild(DWORD wait_ms);
    static int CALLBACK CompareRows(LPARAM a, LPARAM b, LPARAM self);
    CString Cell(int row, int col) const;

    unsigned m_flags;      /* NB_GUI_* flags of the applet. */
    HFONT m_gui_font;      /* The font of the controls. */
    CFont m_fixed;         /* The font of the text view. */
    HACCEL m_accel;        /* The keyboard shortcuts. */
    int m_strip;           /* Height of the options strip. */
    CStatic m_label;       /* "Options:" */
    CEdit m_options;       /* The options of the applet. */
    CButton m_run_button;  /* Run. */
    CButton m_stop_button; /* Stop. */
    CListCtrl m_list;      /* The list view (CSV applets). */
    CEdit m_text;          /* The text view (other applets). */
    CStatusBarCtrl m_status;

    HANDLE m_process;      /* The child process, or NULL. */
    HANDLE m_readers[2];   /* The reader threads, or NULL. */
    BOOL m_running;        /* TRUE while the child runs. */
    BOOL m_stopped;        /* TRUE if the user stopped the child. */

    CString m_pending;     /* CSV output that is not a full record yet. */
    BOOL m_have_header;    /* TRUE after the first CSV record. */
    int m_columns;         /* Number of list columns. */
    CPtrArray m_rows;      /* CStringArray * for each row. */
    int m_sort_column;     /* The sort column, or -1. */
    BOOL m_sort_up;        /* TRUE for ascending order. */
    CString m_last_error;  /* The last line of standard error. */
    CString m_error_tail;  /* Standard error text after the last line end. */
    CString m_error_all;   /* The first 8 KB of standard error. */

    CFindReplaceDialog *m_find; /* The open Find dialog, or NULL. */
    CString m_find_text;   /* The text to find. */
    BOOL m_find_case;      /* TRUE to match the case. */
};

/* The message of the Find dialog. */
static UINT g_find_message = RegisterWindowMessageA(FINDMSGSTRINGA);

/*
 * The message map: it connects the window messages and the commands to
 * the functions of CNbFrame.
 */
BEGIN_MESSAGE_MAP(CNbFrame, CFrameWnd)
    ON_WM_CREATE()
    ON_WM_CLOSE()
    ON_WM_SETFOCUS()
    ON_WM_TIMER()
    ON_MESSAGE(WM_NB_OUTPUT, &CNbFrame::OnOutput)
    ON_MESSAGE(WM_NB_DONE, &CNbFrame::OnDone)
    ON_REGISTERED_MESSAGE(g_find_message, &CNbFrame::OnFindMessage)
    ON_COMMAND(ID_NB_RUN, &CNbFrame::OnRun)
    ON_COMMAND(ID_NB_RUNBTN, &CNbFrame::OnRun)
    ON_COMMAND(ID_NB_STOP, &CNbFrame::OnStop)
    ON_COMMAND(ID_NB_STOPBTN, &CNbFrame::OnStop)
    ON_COMMAND(ID_NB_SAVE, &CNbFrame::OnSave)
    ON_COMMAND(ID_NB_EXIT, &CNbFrame::OnExit)
    ON_COMMAND(ID_NB_COPY, &CNbFrame::OnCopy)
    ON_COMMAND(ID_NB_SELALL, &CNbFrame::OnSelectAll)
    ON_COMMAND(ID_NB_FIND, &CNbFrame::OnFind)
    ON_COMMAND(ID_NB_FINDNEXT, &CNbFrame::OnFindNext)
    ON_COMMAND(ID_NB_ABOUT, &CNbFrame::OnAbout)
    ON_UPDATE_COMMAND_UI(ID_NB_RUN, &CNbFrame::OnUpdateRun)
    ON_UPDATE_COMMAND_UI(ID_NB_STOP, &CNbFrame::OnUpdateStop)
    ON_NOTIFY(LVN_COLUMNCLICK, ID_NB_LIST, &CNbFrame::OnColumnClick)
END_MESSAGE_MAP()

/*
 * Sets the start values of the window.
 */
CNbFrame::CNbFrame()
    : m_flags(nb_gui_flags(g_applet->name)), m_gui_font(NULL), m_accel(NULL), m_strip(0),
      m_process(NULL), m_running(FALSE), m_stopped(FALSE), m_have_header(FALSE),
      m_columns(0), m_sort_column(-1), m_sort_up(TRUE), m_find(NULL), m_find_case(FALSE)
{
    m_readers[0] = NULL;
    m_readers[1] = NULL;
}

/*
 * Frees the rows and the keyboard shortcuts.
 */
CNbFrame::~CNbFrame()
{
    FreeRows();
    if (m_accel != NULL)
        DestroyAcceleratorTable(m_accel);
}

/*
 * Sets the start size of the window.
 */
BOOL CNbFrame::PreCreateWindow(CREATESTRUCT &cs)
{
    if (!CFrameWnd::PreCreateWindow(cs))
        return FALSE;
    cs.cx = 880;
    cs.cy = 540;
    return TRUE;
}

/*
 * Gives the keyboard shortcuts to the window, and runs the applet when
 * the user pushes Enter in the options box.
 */
BOOL CNbFrame::PreTranslateMessage(MSG *msg)
{
    if (msg->message == WM_KEYDOWN && msg->wParam == VK_RETURN &&
        msg->hwnd == m_options.m_hWnd) {
        OnRun();
        return TRUE;
    }
    if (m_accel != NULL && msg->message >= WM_KEYFIRST && msg->message <= WM_KEYLAST &&
        TranslateAcceleratorA(m_hWnd, m_accel, msg))
        return TRUE;
    return CFrameWnd::PreTranslateMessage(msg);
}

/*
 * Puts the options strip at the top, the status bar at the bottom and
 * the list or the text view between them.
 */
void CNbFrame::RecalcLayout(BOOL notify)
{
    CRect rc, sr;
    int w, h, sh = 0, bw = 72, lw = 56, y, ch;

    (void)notify;
    if (m_status.m_hWnd == NULL)
        return;
    GetClientRect(&rc);
    w = rc.Width();
    h = rc.Height();
    m_status.SendMessage(WM_SIZE, 0, 0);
    m_status.GetWindowRect(&sr);
    sh = sr.Height();

    ch = m_strip - 10;
    y = 5;
    m_label.MoveWindow(6, y + 3, lw, ch - 3);
    m_options.MoveWindow(6 + lw, y, w - (6 + lw) - 2 * (bw + 6) - 6 > 40
                                        ? w - (6 + lw) - 2 * (bw + 6) - 6
                                        : 40,
                         ch);
    m_run_button.MoveWindow(w - 2 * (bw + 6), y, bw, ch);
    m_stop_button.MoveWindow(w - (bw + 6), y, bw, ch);
    if (m_list.m_hWnd != NULL)
        m_list.MoveWindow(0, m_strip, w, h - m_strip - sh > 0 ? h - m_strip - sh : 0);
    if (m_text.m_hWnd != NULL)
        m_text.MoveWindow(0, m_strip, w, h - m_strip - sh > 0 ? h - m_strip - sh : 0);
}

/*
 * Makes the menus, the controls and the keyboard shortcuts. Then runs
 * the applet, or waits for the user.
 */
int CNbFrame::OnCreate(LPCREATESTRUCT cs)
{
    static ACCEL keys[] = {
        {FVIRTKEY, VK_F5, ID_NB_RUN},
        {FVIRTKEY | FCONTROL, 'S', ID_NB_SAVE},
        {FVIRTKEY | FCONTROL, 'C', ID_NB_COPY},
        {FVIRTKEY | FCONTROL, 'A', ID_NB_SELALL},
        {FVIRTKEY | FCONTROL, 'F', ID_NB_FIND},
        {FVIRTKEY, VK_F3, ID_NB_FINDNEXT},
    };
    CRect zero(0, 0, 0, 0);
    TEXTMETRICA tm;
    CString start;
    HDC dc;
    int dpi;
    int widths[3] = {220, 360, -1};
    int i;

    if (CFrameWnd::OnCreate(cs) == -1)
        return -1;
    SetIcon(LoadIconA(NULL, (LPCSTR)IDI_APPLICATION), TRUE);
    MakeMenu();
    m_accel = CreateAcceleratorTableA(keys, sizeof keys / sizeof keys[0]);

    m_gui_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    if (m_gui_font == NULL)
        m_gui_font = (HFONT)GetStockObject(SYSTEM_FONT);
    dc = ::GetDC(m_hWnd);
    SelectObject(dc, m_gui_font);
    GetTextMetricsA(dc, &tm);
    dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ::ReleaseDC(m_hWnd, dc);
    m_strip = tm.tmHeight + 18;

    m_label.Create("Options:", WS_CHILD | WS_VISIBLE, zero, this, ID_NB_LABEL);
    m_options.CreateEx(WS_EX_CLIENTEDGE, "EDIT", NULL,
                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, zero, this,
                       ID_NB_OPTIONS);
    m_run_button.Create("Run", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, zero,
                        this, ID_NB_RUNBTN);
    m_stop_button.Create("Stop", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_DISABLED, zero, this,
                         ID_NB_STOPBTN);
    m_status.Create(WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, zero, this, ID_NB_STATUS);
    m_status.SetParts(3, widths);

    if (m_flags & NB_GUI_CSV) {
        m_list.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS, zero,
                      this, ID_NB_LIST);
        m_list.ModifyStyleEx(0, WS_EX_CLIENTEDGE, SWP_FRAMECHANGED);
        m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_HEADERDRAGDROP);
    } else {
        m_text.CreateEx(WS_EX_CLIENTEDGE, "EDIT", NULL,
                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL |
                            ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL |
                            ES_NOHIDESEL,
                        zero, this, ID_NB_TEXT);
        if (!nb_is_win9x())
            m_text.SetLimitText(0x7FFFFFFE);
        m_fixed.CreateFont(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, "Courier New");
        m_text.SetFont(&m_fixed);
    }
    m_label.SendMessage(WM_SETFONT, (WPARAM)m_gui_font, 0);
    m_options.SendMessage(WM_SETFONT, (WPARAM)m_gui_font, 0);
    m_run_button.SendMessage(WM_SETFONT, (WPARAM)m_gui_font, 0);
    m_stop_button.SendMessage(WM_SETFONT, (WPARAM)m_gui_font, 0);
    if (m_list.m_hWnd != NULL)
        m_list.SendMessage(WM_SETFONT, (WPARAM)m_gui_font, 0);

    for (i = 1; i < g_argc; i++)
        nb_gui_append_arg(start, g_argv[i]);
    m_options.SetWindowText(start);

    if (g_selftest || g_argc > 1 || !(m_flags & NB_GUI_MANUAL)) {
        PostMessage(WM_COMMAND, ID_NB_RUN, 0);
    } else {
        Status(0, "Type the options, then push Run");
        m_options.SetFocus();
    }
    if (g_selftest)
        SetTimer(NB_SELFTEST_TIMER, NB_SELFTEST_MS, NULL);
    return 0;
}

/*
 * Makes the menu bar of the window.
 */
void CNbFrame::MakeMenu()
{
    CMenu bar, file, edit, help;

    bar.CreateMenu();
    file.CreatePopupMenu();
    file.AppendMenu(MF_STRING, ID_NB_RUN, "&Run\tF5");
    file.AppendMenu(MF_STRING, ID_NB_STOP, "S&top");
    file.AppendMenu(MF_SEPARATOR, 0, (LPCSTR)NULL);
    file.AppendMenu(MF_STRING, ID_NB_SAVE, "&Save As...\tCtrl+S");
    file.AppendMenu(MF_SEPARATOR, 0, (LPCSTR)NULL);
    file.AppendMenu(MF_STRING, ID_NB_EXIT, "E&xit");
    edit.CreatePopupMenu();
    edit.AppendMenu(MF_STRING, ID_NB_COPY, "&Copy\tCtrl+C");
    edit.AppendMenu(MF_STRING, ID_NB_SELALL, "Select &All\tCtrl+A");
    edit.AppendMenu(MF_SEPARATOR, 0, (LPCSTR)NULL);
    edit.AppendMenu(MF_STRING, ID_NB_FIND, "&Find...\tCtrl+F");
    edit.AppendMenu(MF_STRING, ID_NB_FINDNEXT, "Find &Next\tF3");
    help.CreatePopupMenu();
    help.AppendMenu(MF_STRING, ID_NB_ABOUT, "&About neobox");
    bar.AppendMenu(MF_POPUP, (UINT_PTR)file.Detach(), "&File");
    bar.AppendMenu(MF_POPUP, (UINT_PTR)edit.Detach(), "&Edit");
    bar.AppendMenu(MF_POPUP, (UINT_PTR)help.Detach(), "&Help");
    SetMenu(&bar);
    bar.Detach();
}

/*
 * Stops the child (if it runs) and closes the window.
 */
void CNbFrame::OnClose()
{
    StopChild(5000);
    CFrameWnd::OnClose();
}

/*
 * Gives the keyboard focus to the list or the text view.
 */
void CNbFrame::OnSetFocus(CWnd *old)
{
    (void)old;
    if (m_list.m_hWnd != NULL)
        m_list.SetFocus();
    else if (m_text.m_hWnd != NULL)
        m_text.SetFocus();
}

/*
 * The self test did not end in time: stops the child and closes the
 * window with exit code 4.
 */
void CNbFrame::OnTimer(UINT_PTR id)
{
    if (id != NB_SELFTEST_TIMER)
        return;
    KillTimer(NB_SELFTEST_TIMER);
    printf("gui: applet=%s timeout\n", g_applet->name);
    fflush(stdout);
    g_exit = 4;
    PostMessage(WM_CLOSE);
}

/*
 * Writes a text into a part of the status bar.
 */
void CNbFrame::Status(int part, const char *text)
{
    if (m_status.m_hWnd != NULL)
        m_status.SetText(text, part, 0);
}

/*
 * Enables or disables the Run and Stop buttons for the run state.
 */
void CNbFrame::SetRunning(BOOL running)
{
    m_running = running;
    m_run_button.EnableWindow(!running);
    m_stop_button.EnableWindow(running);
    Status(0, running ? "Running..." : "Ready");
}

/*
 * Frees the rows of the list.
 */
void CNbFrame::FreeRows()
{
    int i;

    for (i = 0; i < m_rows.GetSize(); i++)
        delete (CStringArray *)m_rows[i];
    m_rows.RemoveAll();
}

/*
 * Removes the output of the last run from the window.
 */
void CNbFrame::ClearOutput()
{
    if (m_list.m_hWnd != NULL) {
        m_list.DeleteAllItems();
        while (m_columns > 0)
            m_list.DeleteColumn(--m_columns);
    }
    if (m_text.m_hWnd != NULL)
        m_text.SetWindowText("");
    FreeRows();
    m_pending.Empty();
    m_have_header = FALSE;
    m_sort_column = -1;
    m_last_error.Empty();
    m_error_tail.Empty();
    m_error_all.Empty();
    Status(1, "");
    Status(2, "");
}

/*
 * Starts "neobox.exe APPLET [-c] OPTIONS" with pipes for its output,
 * and starts the reader threads.
 */
void CNbFrame::OnRun()
{
    char exe[MAX_PATH];
    CString cmd, options;
    HANDLE out_r = NULL, out_w = NULL, err_r = NULL, err_w = NULL, nul;
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    struct nb_reader *ro, *re = NULL;
    BOOL csv = (m_flags & NB_GUI_CSV) != 0;
    DWORD flags, tid;

    if (m_running)
        return;
    ClearOutput();
    m_stopped = FALSE;
    if (GetModuleFileNameA(NULL, exe, sizeof exe) == 0)
        return;
    nb_gui_append_arg(cmd, exe);
    cmd += ' ';
    cmd += g_applet->name;
    if (csv)
        cmd += " -c";
    m_options.GetWindowText(options);
    options.TrimLeft();
    options.TrimRight();
    if (!options.IsEmpty()) {
        cmd += ' ';
        cmd += options;
    }

    if (!nb_gui_pipe(&out_r, &out_w)) {
        Status(0, "Cannot make a pipe");
        return;
    }
    if (csv && !nb_gui_pipe(&err_r, &err_w)) {
        CloseHandle(out_r);
        CloseHandle(out_w);
        Status(0, "Cannot make a pipe");
        return;
    }
    sa.nLength = sizeof sa;
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                      OPEN_EXISTING, 0, NULL);

    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdInput = nul;
    si.hStdOutput = out_w;
    si.hStdError = csv ? err_w : out_w;
    /* Windows 9x does not know CREATE_NO_WINDOW; DETACHED_PROCESS then
     * prevents a console window. */
    flags = nb_is_win9x() ? DETACHED_PROCESS : CREATE_NO_WINDOW;
    ZeroMemory(&pi, sizeof pi);
    if (!CreateProcessA(exe, cmd.GetBuffer(0), NULL, NULL, TRUE, flags, NULL, NULL, &si,
                        &pi)) {
        cmd.ReleaseBuffer();
        CloseHandle(out_r);
        CloseHandle(out_w);
        if (csv) {
            CloseHandle(err_r);
            CloseHandle(err_w);
        }
        if (nul != INVALID_HANDLE_VALUE)
            CloseHandle(nul);
        Status(0, "Cannot start neobox.exe");
        return;
    }
    cmd.ReleaseBuffer();
    CloseHandle(pi.hThread);
    CloseHandle(out_w);
    if (csv)
        CloseHandle(err_w);
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle(nul);
    m_process = pi.hProcess;

    ro = (struct nb_reader *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *ro);
    if (csv)
        re = (struct nb_reader *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *re);
    if (ro == NULL || (csv && re == NULL)) {
        TerminateProcess(m_process, 1);
        CloseHandle(m_process);
        m_process = NULL;
        CloseHandle(out_r);
        if (csv)
            CloseHandle(err_r);
        if (ro != NULL)
            HeapFree(GetProcessHeap(), 0, ro);
        if (re != NULL)
            HeapFree(GetProcessHeap(), 0, re);
        Status(0, "Out of memory");
        return;
    }
    if (re != NULL) {
        re->hwnd = m_hWnd;
        re->pipe = err_r;
        re->stream = NB_STREAM_ERR;
        m_readers[1] = CreateThread(NULL, 0, nb_gui_reader, re, 0, &tid);
    }
    ro->hwnd = m_hWnd;
    ro->pipe = out_r;
    ro->stream = NB_STREAM_OUT;
    ro->other = m_readers[1];
    ro->process = m_process;
    m_readers[0] = CreateThread(NULL, 0, nb_gui_reader, ro, 0, &tid);
    SetRunning(TRUE);
}

/*
 * Stops the child process. The reader threads then send WM_NB_DONE.
 */
void CNbFrame::OnStop()
{
    if (!m_running || m_process == NULL)
        return;
    m_stopped = TRUE;
    TerminateProcess(m_process, 1);
}

/*
 * Stops the child (if it runs) and waits at most wait_ms for the reader
 * threads. Closes the handles.
 */
void CNbFrame::StopChild(DWORD wait_ms)
{
    int i;

    if (m_process != NULL && m_running)
        TerminateProcess(m_process, 1);
    for (i = 0; i < 2; i++) {
        if (m_readers[i] != NULL) {
            WaitForSingleObject(m_readers[i], wait_ms);
            CloseHandle(m_readers[i]);
            m_readers[i] = NULL;
        }
    }
    if (m_process != NULL) {
        CloseHandle(m_process);
        m_process = NULL;
    }
    m_running = FALSE;
}

/*
 * Gets a block of output from a reader thread, and adds it to the list
 * or the text view.
 */
LRESULT CNbFrame::OnOutput(WPARAM wparam, LPARAM lparam)
{
    struct nb_chunk *c = (struct nb_chunk *)lparam;

    if (c == NULL)
        return 0;
    if (wparam == NB_STREAM_ERR)
        AddError(c->data, c->len);
    else if (m_flags & NB_GUI_CSV)
        AddCsv(c->data, c->len, FALSE);
    else
        AddText(c->data, c->len);
    HeapFree(GetProcessHeap(), 0, c);
    return 0;
}

/*
 * The child stopped. Shows the exit code, sets the column widths and,
 * in the self test, writes the summary and closes the window.
 */
LRESULT CNbFrame::OnDone(WPARAM wparam, LPARAM lparam)
{
    char buf[96];
    int i, text_len = 0;

    (void)lparam;
    if (m_flags & NB_GUI_CSV) {
        AddCsv("", 0, TRUE);
        if (m_list.GetItemCount() < 5000) {
            for (i = 0; i < m_columns; i++)
                m_list.SetColumnWidth(i, LVSCW_AUTOSIZE_USEHEADER);
        }
    } else if (m_text.m_hWnd != NULL) {
        text_len = m_text.GetWindowTextLength();
    }
    StopChild(5000);
    SetRunning(FALSE);
    if (m_stopped)
        lstrcpyA(buf, "Stopped");
    else
        wsprintfA(buf, "Done, exit code %lu", (unsigned long)wparam);
    Status(0, buf);
    ShowCount();

    /* A CSV applet that wrote no CSV wrote its reason (for example its
     * usage text) to standard error. Show all of it. */
    if ((m_flags & NB_GUI_CSV) && m_columns == 0 && !m_error_all.IsEmpty() && !g_selftest &&
        !m_stopped)
        ::MessageBoxA(m_hWnd, m_error_all, g_applet->name, MB_ICONINFORMATION);

    if (g_selftest) {
        BOOL ok = (m_flags & NB_GUI_CSV) ? m_columns > 0 : text_len > 0;
        KillTimer(NB_SELFTEST_TIMER);
        printf("gui: applet=%s view=%s columns=%d rows=%d text=%d exit=%lu\n",
               g_applet->name, (m_flags & NB_GUI_CSV) ? "list" : "text", m_columns,
               m_list.m_hWnd != NULL ? m_list.GetItemCount() : 0, text_len,
               (unsigned long)wparam);
        fflush(stdout);
        g_exit = ok ? 0 : 3;
        PostMessage(WM_CLOSE);
    }
    return 0;
}

/*
 * Shows the number of rows (list) or lines (text) in the status bar.
 */
void CNbFrame::ShowCount()
{
    char buf[64];

    if (m_list.m_hWnd != NULL)
        wsprintfA(buf, "%d rows", m_list.GetItemCount());
    else
        wsprintfA(buf, "%d lines", m_text.GetLineCount());
    Status(1, buf);
}

/*
 * Adds text output to the text view. Changes each LF without a CR
 * into CR LF, as the edit control needs. On Windows 9x, removes the
 * oldest lines if the text gets too long.
 */
void CNbFrame::AddText(const char *data, DWORD len)
{
    CString s;
    DWORD i;
    int n;

    for (i = 0; i < len; i++) {
        if (data[i] == '\n' && (i == 0 || data[i - 1] != '\r'))
            s += '\r';
        if (data[i] != '\0')
            s += data[i];
    }
    n = m_text.GetWindowTextLength();
    if (nb_is_win9x() && n + s.GetLength() > NB_TEXT_MAX_9X) {
        int cut = m_text.LineIndex(m_text.LineFromChar(n + s.GetLength() - NB_TEXT_KEEP_9X));
        if (cut > 0) {
            m_text.SetSel(0, cut, TRUE);
            m_text.ReplaceSel("");
        }
        n = m_text.GetWindowTextLength();
    }
    m_text.SetSel(n, n);
    m_text.ReplaceSel(s);
}

/*
 * Adds CSV output to the list. Adds each full record. Keeps the rest
 * until more output comes. If flush is TRUE, also adds the rest.
 */
void CNbFrame::AddCsv(const char *data, DWORD len, BOOL flush)
{
    const char *p;
    int start = 0, i, n;
    BOOL quoted = FALSE;

    if (len > 0) {
        CString add(data, (int)len);
        m_pending += add;
    }
    p = (LPCSTR)m_pending;
    n = m_pending.GetLength();
    m_list.SetRedraw(FALSE);
    for (i = 0; i < n; i++) {
        if (p[i] == '"') {
            quoted = !quoted;
        } else if (p[i] == '\n' && !quoted) {
            int end = i;
            if (end > start && p[end - 1] == '\r')
                end--;
            AddRecord(p + start, end - start);
            start = i + 1;
        }
    }
    if (flush && start < n) {
        int end = n;
        while (end > start && (p[end - 1] == '\r' || p[end - 1] == '\n'))
            end--;
        AddRecord(p + start, end - start);
        start = n;
    }
    m_list.SetRedraw(TRUE);
    m_pending = m_pending.Mid(start);
    if (m_list.m_hWnd != NULL)
        m_list.Invalidate();
    ShowCount();
}

/*
 * Adds one CSV record to the list. The first record gives the column
 * names. Adds more columns if a row has more fields.
 */
void CNbFrame::AddRecord(const char *rec, int len)
{
    CStringArray *row;
    CStringArray fields;
    int i, item;

    if (len == 0)
        return;
    nb_gui_csv_fields(rec, len, fields);
    if (!m_have_header) {
        for (i = 0; i < fields.GetSize(); i++)
            m_list.InsertColumn(i, fields[i], LVCFMT_LEFT, 120);
        m_columns = (int)fields.GetSize();
        m_have_header = TRUE;
        return;
    }
    while (m_columns < fields.GetSize()) {
        char name[32];
        wsprintfA(name, "Column %d", m_columns + 1);
        m_list.InsertColumn(m_columns, name, LVCFMT_LEFT, 120);
        m_columns++;
    }
    row = new CStringArray;
    row->Copy(fields);
    m_rows.Add(row);
    item = m_list.InsertItem(LVIF_TEXT | LVIF_PARAM, m_list.GetItemCount(), fields[0], 0, 0, 0,
                             (LPARAM)(m_rows.GetSize() - 1));
    for (i = 1; i < fields.GetSize(); i++)
        m_list.SetItemText(item, i, fields[i]);
}

/*
 * Keeps standard error output of a CSV applet, and shows its last line
 * in the status bar.
 */
void CNbFrame::AddError(const char *data, DWORD len)
{
    CString add(data, (int)len);
    int nl;

    m_error_tail += add;
    if (m_error_all.GetLength() < 8192)
        m_error_all += add;
    while ((nl = m_error_tail.Find('\n')) >= 0) {
        CString line = m_error_tail.Left(nl);
        line.TrimRight();
        if (!line.IsEmpty())
            m_last_error = line;
        m_error_tail = m_error_tail.Mid(nl + 1);
    }
    Status(2, m_last_error);
}

/*
 * Returns the text of a cell. row is an index into m_rows.
 */
CString CNbFrame::Cell(int row, int col) const
{
    const CStringArray *r;

    if (row < 0 || row >= m_rows.GetSize())
        return CString();
    r = (const CStringArray *)m_rows[row];
    return col < r->GetSize() ? r->GetAt(col) : CString();
}

/*
 * Compares two rows for the sort. Compares numbers as numbers, and
 * other text without case.
 */
int CALLBACK CNbFrame::CompareRows(LPARAM a, LPARAM b, LPARAM self)
{
    const CNbFrame *f = (const CNbFrame *)self;
    CString x = f->Cell((int)a, f->m_sort_column);
    CString y = f->Cell((int)b, f->m_sort_column);
    double dx, dy;
    int r;

    if (nb_gui_number(x, &dx) && nb_gui_number(y, &dy))
        r = dx < dy ? -1 : dx > dy ? 1 : 0;
    else
        r = lstrcmpiA(x, y);
    return f->m_sort_up ? r : -r;
}

/*
 * Sorts the list by the column that the user clicked. A second click
 * on the same column changes the order.
 */
void CNbFrame::OnColumnClick(NMHDR *hdr, LRESULT *result)
{
    NMLISTVIEW *nm = (NMLISTVIEW *)hdr;

    if (nm->iSubItem == m_sort_column)
        m_sort_up = !m_sort_up;
    else
        m_sort_up = TRUE;
    m_sort_column = nm->iSubItem;
    m_list.SortItems(CompareRows, (DWORD_PTR)this);
    *result = 0;
}

/*
 * Asks for a file name and saves the output: CSV for the list, text for
 * the text view.
 */
void CNbFrame::OnSave()
{
    BOOL csv = (m_flags & NB_GUI_CSV) != 0;
    CFileDialog dlg(FALSE, csv ? "csv" : "txt", g_applet->name,
                    OFN_HIDEREADONLY | OFN_OVERWRITEPROMPT,
                    csv ? "CSV files (*.csv)|*.csv|All files (*.*)|*.*||"
                        : "Text files (*.txt)|*.txt|All files (*.*)|*.*||",
                    this, 0, FALSE);

    if (dlg.DoModal() == IDOK)
        SaveFile(dlg.GetPathName());
}

/*
 * Writes the output to the file path. The list goes out as CSV, in the
 * order that the list shows.
 */
void CNbFrame::SaveFile(const char *path)
{
    HANDLE h;
    BOOL ok = TRUE;

    h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        ::MessageBoxA(m_hWnd, "Cannot make the file.", "neobox", MB_ICONSTOP);
        return;
    }
    if (m_list.m_hWnd != NULL) {
        int r, c, n = m_list.GetItemCount();
        CHeaderCtrl *hdr = m_list.GetHeaderCtrl();
        for (r = -1; r < n && ok; r++) {
            CString line;
            for (c = 0; c < m_columns; c++) {
                CString v;
                if (r < 0) {
                    char name[256];
                    HDITEMA hi;
                    ZeroMemory(&hi, sizeof hi);
                    hi.mask = HDI_TEXT;
                    hi.pszText = name;
                    hi.cchTextMax = sizeof name;
                    name[0] = '\0';
                    if (hdr != NULL)
                        hdr->GetItem(c, &hi);
                    v = name;
                } else {
                    v = Cell((int)m_list.GetItemData(r), c);
                }
                v.Replace("\"", "\"\"");
                if (c > 0)
                    line += ',';
                line += '"';
                line += v;
                line += '"';
            }
            line += "\r\n";
            ok = nb_gui_write(h, line, (DWORD)line.GetLength());
        }
    } else {
        CString text;
        m_text.GetWindowText(text);
        ok = nb_gui_write(h, text, (DWORD)text.GetLength());
    }
    CloseHandle(h);
    if (!ok)
        ::MessageBoxA(m_hWnd, "Cannot write the file.", "neobox", MB_ICONSTOP);
}

/*
 * Closes the window.
 */
void CNbFrame::OnExit()
{
    PostMessage(WM_CLOSE);
}

/*
 * Copies the selection to the clipboard. In the options box and in the
 * text view, copies the selected text. In the list, copies the rows
 * that the user selected, or all rows if the user selected none. Tabs
 * go between the cells.
 */
void CNbFrame::OnCopy()
{
    CWnd *focus = GetFocus();
    CString out;
    int r, c, n;
    BOOL any;

    if (focus == &m_options || (focus != NULL && focus->m_hWnd == m_options.m_hWnd)) {
        m_options.Copy();
        return;
    }
    if (m_text.m_hWnd != NULL) {
        int a, b;
        m_text.GetSel(a, b);
        if (a == b)
            m_text.SetSel(0, -1);
        m_text.Copy();
        return;
    }
    n = m_list.GetItemCount();
    any = m_list.GetSelectedCount() > 0;
    for (r = 0; r < n; r++) {
        if (any && (m_list.GetItemState(r, LVIS_SELECTED) & LVIS_SELECTED) == 0)
            continue;
        for (c = 0; c < m_columns; c++) {
            if (c > 0)
                out += '\t';
            out += Cell((int)m_list.GetItemData(r), c);
        }
        out += "\r\n";
    }
    if (!nb_gui_clipboard(m_hWnd, out))
        MessageBeep(MB_ICONEXCLAMATION);
}

/*
 * Selects all the text or all the rows.
 */
void CNbFrame::OnSelectAll()
{
    CWnd *focus = GetFocus();
    int i, n;

    if (focus != NULL && focus->m_hWnd == m_options.m_hWnd) {
        m_options.SetSel(0, -1);
        return;
    }
    if (m_text.m_hWnd != NULL) {
        m_text.SetSel(0, -1);
        return;
    }
    n = m_list.GetItemCount();
    for (i = 0; i < n; i++)
        m_list.SetItemState(i, LVIS_SELECTED, LVIS_SELECTED);
}

/*
 * Opens the Find dialog.
 */
void CNbFrame::OnFind()
{
    if (m_find != NULL) {
        m_find->SetFocus();
        return;
    }
    m_find = new CFindReplaceDialog;
    if (!m_find->Create(TRUE, m_find_text, NULL, FR_DOWN | FR_HIDEUPDOWN | FR_HIDEWHOLEWORD,
                        this)) {
        m_find = NULL;
        return;
    }
    m_find->ShowWindow(SW_SHOW);
}

/*
 * Finds the next match of the last text, or opens the Find dialog if
 * there is no text yet.
 */
void CNbFrame::OnFindNext()
{
    if (m_find_text.IsEmpty()) {
        OnFind();
        return;
    }
    if (m_list.m_hWnd != NULL)
        FindInList();
    else
        FindInText();
}

/*
 * Gets the messages of the Find dialog.
 */
LRESULT CNbFrame::OnFindMessage(WPARAM wparam, LPARAM lparam)
{
    CFindReplaceDialog *dlg = CFindReplaceDialog::GetNotifier(lparam);

    (void)wparam;
    if (dlg == NULL)
        return 0;
    if (dlg->IsTerminating()) {
        m_find = NULL;
        return 0;
    }
    if (dlg->FindNext()) {
        m_find_text = dlg->GetFindString();
        m_find_case = dlg->MatchCase();
        OnFindNext();
    }
    return 0;
}

/*
 * Selects the next row after the selected row that contains the text in
 * one of its cells. Starts again at the top after the last row.
 */
void CNbFrame::FindInList()
{
    CString what = nb_gui_fold(m_find_text, m_find_case);
    int n = m_list.GetItemCount();
    int start = m_list.GetNextItem(-1, LVNI_SELECTED) + 1;
    int i, c;

    for (i = 0; i < n; i++) {
        int r = (start + i) % n;
        int row = (int)m_list.GetItemData(r);
        for (c = 0; c < m_columns; c++) {
            if (nb_gui_fold(Cell(row, c), m_find_case).Find(what) >= 0) {
                int s = -1;
                while ((s = m_list.GetNextItem(s, LVNI_SELECTED)) >= 0)
                    m_list.SetItemState(s, 0, LVIS_SELECTED);
                m_list.SetItemState(r, LVIS_SELECTED | LVIS_FOCUSED,
                                    LVIS_SELECTED | LVIS_FOCUSED);
                m_list.EnsureVisible(r, FALSE);
                Status(2, "");
                return;
            }
        }
    }
    MessageBeep(MB_ICONEXCLAMATION);
    Status(2, "The text was not found");
}

/*
 * Selects the next match of the text after the selection in the text
 * view. Starts again at the top after the end.
 */
void CNbFrame::FindInText()
{
    CString all, what = nb_gui_fold(m_find_text, m_find_case);
    int a, b, pos;

    m_text.GetWindowText(all);
    all = nb_gui_fold(all, m_find_case);
    m_text.GetSel(a, b);
    pos = all.Find(what, b);
    if (pos < 0)
        pos = all.Find(what);
    if (pos < 0) {
        MessageBeep(MB_ICONEXCLAMATION);
        Status(2, "The text was not found");
        return;
    }
    m_text.SetSel(pos, pos + what.GetLength());
    Status(2, "");
}

/*
 * Shows the name, version and licence of neobox.
 */
void CNbFrame::OnAbout()
{
    CString text;

    text.Format("neobox %s\n\nApplet: %s - %s\n\nLicence: GPL-3.0-or-later.\n"
                "The window uses clang-retro MFC (Apache-2.0 WITH LLVM-exception).",
                NEOBOX_VERSION, g_applet->name, g_applet->summary);
    ::MessageBoxA(m_hWnd, text, "About neobox", MB_ICONINFORMATION);
}

/*
 * Enables the Run command when the child does not run.
 */
void CNbFrame::OnUpdateRun(CCmdUI *ui)
{
    ui->Enable(!m_running);
}

/*
 * Enables the Stop command when the child runs.
 */
void CNbFrame::OnUpdateStop(CCmdUI *ui)
{
    ui->Enable(m_running);
}

/* The MFC application object of the window mode. */
class CNbGuiApp : public CWinApp {
public:
    /*
     * Gives the application name "neobox" to MFC.
     */
    CNbGuiApp() : CWinApp("neobox") {}
    virtual BOOL InitApplication();
    virtual BOOL InitInstance();
};

/*
 * Does not read the profile settings: the window mode keeps no
 * settings.
 */
BOOL CNbGuiApp::InitApplication()
{
    return TRUE;
}

/*
 * Makes and shows the main window.
 */
BOOL CNbGuiApp::InitInstance()
{
    CNbFrame *frame = new CNbFrame;
    CString title;

    title.Format("%s - %s (neobox)", g_applet->name, g_applet->summary);
    if (!frame->Create(NULL, title)) {
        delete frame;
        return FALSE;
    }
    m_pMainWnd = frame;
    frame->ShowWindow(g_selftest ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
    frame->UpdateWindow();
    return TRUE;
}

/* MFC needs one application object. */
static CNbGuiApp g_app;

/*
 * Starts MFC, opens the window and runs the message loop (refer to
 * nbgui.h). Does the same steps as AfxWinMain.
 */
int nb_gui_main(const struct nb_applet *a, int argc, char **argv, BOOL selftest)
{
    CWinApp *app = AfxGetApp();
    INITCOMMONCONTROLSEX icc;
    BOOL(WINAPI * init_ex)(const INITCOMMONCONTROLSEX *);

    g_applet = a;
    g_argc = argc;
    g_argv = argv;
    g_selftest = selftest;
    g_exit = 0;

    /* InitCommonControlsEx is not in the first comctl32.dll of
     * Windows 95. Then InitCommonControls does the same work. */
    init_ex = (BOOL(WINAPI *)(const INITCOMMONCONTROLSEX *))(void *)nb_proc(
        "comctl32.dll", "InitCommonControlsEx");
    icc.dwSize = sizeof icc;
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES;
    if (init_ex == NULL || !init_ex(&icc))
        InitCommonControls();

    if (app == NULL || !AfxWinInit(GetModuleHandleA(NULL), NULL, GetCommandLineA(), SW_SHOW)) {
        fprintf(stderr, "neobox: cannot start the window mode\n");
        return 1;
    }
    if (!app->InitApplication() || !app->InitInstance()) {
        if (app->m_pMainWnd != NULL)
            app->m_pMainWnd->DestroyWindow();
        app->ExitInstance();
        AfxWinTerm();
        fprintf(stderr, "neobox: cannot open the window\n");
        return 1;
    }
    app->Run();
    AfxWinTerm();
    return g_exit;
}

#if defined(__i386__)
/*
 * clang-retro MFC calls five Unicode functions in code that neobox does
 * not use: CStringW, OLE documents and Unicode tooltips. Windows 9x has
 * these functions only as stubs. The functions below replace them in
 * the x86 program, so that neobox.exe does not import them. They give
 * the same result with ANSI functions. The asm labels give them the
 * names of the Windows functions and of their import pointers.
 */
extern "C" int WINAPI nb_w_lstrcmpi(LPCWSTR a, LPCWSTR b) __asm__("_lstrcmpiW@8");
extern "C" LPWSTR WINAPI nb_w_lstrcpyn(LPWSTR d, LPCWSTR s, int n) __asm__("_lstrcpynW@12");
extern "C" int WINAPI nb_w_load_string(HINSTANCE h, UINT id, LPWSTR buf, int n)
    __asm__("_LoadStringW@16");
extern "C" HDC WINAPI nb_w_create_dc(LPCWSTR drv, LPCWSTR dev, LPCWSTR out, const void *dm)
    __asm__("_CreateDCW@16");
extern "C" int __cdecl nb_w_sprintf(LPWSTR buf, LPCWSTR fmt, ...) __asm__("_wsprintfW");

/*
 * Compares two wide strings. The comparison ignores the case of ASCII
 * letters. Replaces lstrcmpiW.
 */
int WINAPI nb_w_lstrcmpi(LPCWSTR a, LPCWSTR b)
{
    for (;; a++, b++) {
        WCHAR x = *a, y = *b;
        if (x >= 'A' && x <= 'Z')
            x = (WCHAR)(x + 32);
        if (y >= 'A' && y <= 'Z')
            y = (WCHAR)(y + 32);
        if (x != y)
            return x < y ? -1 : 1;
        if (x == 0)
            return 0;
    }
}

/*
 * Copies at most n - 1 wide characters and a final NUL. Replaces
 * lstrcpynW.
 */
LPWSTR WINAPI nb_w_lstrcpyn(LPWSTR d, LPCWSTR s, int n)
{
    int i;

    if (d == NULL || s == NULL || n <= 0)
        return d;
    for (i = 0; i < n - 1 && s[i] != 0; i++)
        d[i] = s[i];
    d[i] = 0;
    return d;
}

/*
 * Loads a string resource as ANSI and changes it to UTF-16. Replaces
 * LoadStringW.
 */
int WINAPI nb_w_load_string(HINSTANCE h, UINT id, LPWSTR buf, int n)
{
    char a[1024];
    int len;

    if (buf == NULL || n <= 0)
        return 0;
    len = LoadStringA(h, id, a, sizeof a);
    if (len <= 0) {
        buf[0] = 0;
        return 0;
    }
    len = MultiByteToWideChar(CP_ACP, 0, a, len, buf, n - 1);
    buf[len] = 0;
    return len;
}

/*
 * Changes a wide string to ANSI in out (size bytes). A NULL string
 * gives NULL.
 */
static const char *nb_w_narrow(LPCWSTR s, char *out, int size)
{
    if (s == NULL)
        return NULL;
    if (WideCharToMultiByte(CP_ACP, 0, s, -1, out, size, NULL, NULL) == 0)
        out[0] = '\0';
    return out;
}

/*
 * Makes a device context with CreateDCA. The device mode is not used:
 * the device gets its default settings. Replaces CreateDCW.
 */
HDC WINAPI nb_w_create_dc(LPCWSTR drv, LPCWSTR dev, LPCWSTR out, const void *dm)
{
    char a[MAX_PATH], b[MAX_PATH], c[MAX_PATH];

    (void)dm;
    return CreateDCA(nb_w_narrow(drv, a, sizeof a), nb_w_narrow(dev, b, sizeof b),
                     nb_w_narrow(out, c, sizeof c), NULL);
}

/*
 * Formats a wide string with wvsprintfA and changes the result to
 * UTF-16. The format and %s arguments must be ASCII. Replaces wsprintfW
 * for the one format that MFC uses ("Embedding %lu").
 */
int __cdecl nb_w_sprintf(LPWSTR buf, LPCWSTR fmt, ...)
{
    char f[256], a[1024];
    va_list ap;
    int len;

    nb_w_narrow(fmt, f, sizeof f);
    va_start(ap, fmt);
    len = wvsprintfA(a, f, ap);
    va_end(ap);
    if (len < 0)
        len = 0;
    len = MultiByteToWideChar(CP_ACP, 0, a, len, buf, 1024);
    buf[len] = 0;
    return len;
}

/* The import pointers, for callers that use __declspec(dllimport). */
extern "C" void *nb_imp_lstrcmpi __asm__("__imp__lstrcmpiW@8");
extern "C" void *nb_imp_lstrcpyn __asm__("__imp__lstrcpynW@12");
extern "C" void *nb_imp_load_string __asm__("__imp__LoadStringW@16");
extern "C" void *nb_imp_create_dc __asm__("__imp__CreateDCW@16");
extern "C" void *nb_imp_sprintf __asm__("__imp__wsprintfW");
void *nb_imp_lstrcmpi = (void *)nb_w_lstrcmpi;
void *nb_imp_lstrcpyn = (void *)nb_w_lstrcpyn;
void *nb_imp_load_string = (void *)nb_w_load_string;
void *nb_imp_create_dc = (void *)nb_w_create_dc;
void *nb_imp_sprintf = (void *)nb_w_sprintf;
#endif
