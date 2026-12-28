// GitSearchDlg.cpp : implementation file
//

#include "pch.h"
#include "framework.h"
#include "GitSearch.h"
#include "GitSearchDlg.h"
#include "afxdialogex.h"

#include <shellapi.h>
#include <shlobj.h>

#pragma comment(lib, "shell32.lib")

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {

enum Column
{
    ColRepo = 0,
    ColSeverity,
    ColRule,
    ColSecret,
    ColCommit,
    ColAuthor,
    ColDate,
    ColFile,
    ColValidity,
    ColCount
};

struct ColumnDef
{
    const wchar_t* title;
    int width;
};

const ColumnDef kColumns[ColCount] = {
    { L"Repository", 150 },
    { L"Severity", 62 },
    { L"Rule", 130 },
    { L"Secret", 210 },
    { L"Commit", 62 },
    { L"Author", 90 },
    { L"Date", 90 },
    { L"File:Line", 150 },
    { L"Token", 60 },
};

COLORREF SeverityColor(const std::wstring& severity)
{
    if (severity == L"CRITICAL")
        return RGB(200, 0, 0);
    if (severity == L"HIGH")
        return RGB(200, 90, 0);
    if (severity == L"MEDIUM")
        return RGB(150, 110, 0);
    return RGB(60, 60, 60);
}

void SetClipboardText(HWND owner, const std::wstring& text)
{
    if (!::OpenClipboard(owner))
        return;
    ::EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem)
    {
        void* target = ::GlobalLock(mem);
        if (target)
        {
            ::memcpy(target, text.c_str(), bytes);
            ::GlobalUnlock(mem);
            ::SetClipboardData(CF_UNICODETEXT, mem);
        }
    }
    ::CloseClipboard();
}

} // namespace

// CAboutDlg dialog used for App About

class CAboutDlg : public CDialogEx
{
public:
    CAboutDlg();

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_ABOUTBOX };
#endif

protected:
    virtual void DoDataExchange(CDataExchange* pDX);

    DECLARE_MESSAGE_MAP()
};

CAboutDlg::CAboutDlg() : CDialogEx(IDD_ABOUTBOX)
{
}

void CAboutDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CAboutDlg, CDialogEx)
END_MESSAGE_MAP()


// CGitSearchDlg dialog

CGitSearchDlg::CGitSearchDlg(CWnd* pParent /*=nullptr*/)
    : CDialogEx(IDD_GITSEARCH_DIALOG, pParent)
{
    m_hIcon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

void CGitSearchDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CGitSearchDlg, CDialogEx)
    ON_WM_SYSCOMMAND()
    ON_WM_PAINT()
    ON_WM_QUERYDRAGICON()
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
    ON_WM_CLOSE()
    ON_BN_CLICKED(IDC_BTN_START, &CGitSearchDlg::OnStart)
    ON_BN_CLICKED(IDC_BTN_STOP, &CGitSearchDlg::OnStop)
    ON_BN_CLICKED(IDC_BTN_EXPORT, &CGitSearchDlg::OnExport)
    ON_BN_CLICKED(IDC_BTN_OPEN, &CGitSearchDlg::OnOpenOutput)
    ON_BN_CLICKED(IDC_BTN_BROWSE, &CGitSearchDlg::OnBrowseOutput)
    ON_EN_CHANGE(IDC_EDIT_DAYS, &CGitSearchDlg::OnDaysChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_LIST, &CGitSearchDlg::OnListDblClk)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_LIST, &CGitSearchDlg::OnListCustomDraw)
    ON_MESSAGE(WM_APP_PROGRESS, &CGitSearchDlg::OnProgressMessage)
    ON_MESSAGE(WM_APP_FINDING, &CGitSearchDlg::OnFindingMessage)
    ON_MESSAGE(WM_APP_LOG, &CGitSearchDlg::OnLogMessage)
    ON_MESSAGE(WM_APP_DONE, &CGitSearchDlg::OnDoneMessage)
END_MESSAGE_MAP()


// CGitSearchDlg message handlers

BOOL CGitSearchDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    ASSERT((IDM_ABOUTBOX & 0xFFF0) == IDM_ABOUTBOX);
    ASSERT(IDM_ABOUTBOX < 0xF000);

    CMenu* pSysMenu = GetSystemMenu(FALSE);
    if (pSysMenu != nullptr)
    {
        CString strAboutMenu;
        if (strAboutMenu.LoadString(IDS_ABOUTBOX) && !strAboutMenu.IsEmpty())
        {
            pSysMenu->AppendMenu(MF_SEPARATOR);
            pSysMenu->AppendMenu(MF_STRING, IDM_ABOUTBOX, strAboutMenu);
        }
    }

    SetIcon(m_hIcon, TRUE);
    SetIcon(m_hIcon, FALSE);

    m_list.SubclassDlgItem(IDC_LIST, this);
    m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    for (int i = 0; i < ColCount; ++i)
        m_list.InsertColumn(i, kColumns[i].title, LVCFMT_LEFT, kColumns[i].width);

    m_progress.SubclassDlgItem(IDC_PROGRESS, this);
    m_progress.SetRange32(0, 100);
    m_progress.SetPos(0);

    SetDlgItemText(IDC_EDIT_MAX, L"100");
    SetDlgItemText(IDC_EDIT_DAYS, L"7");
    SetDlgItemText(IDC_EDIT_QUERY, BuildDefaultQuery().c_str());
    SetDlgItemText(IDC_EDIT_OUT, DefaultOutputDir().c_str());
    CheckDlgButton(IDC_CHK_VALIDATE, BST_CHECKED);
    CheckDlgButton(IDC_CHK_SHALLOW, BST_UNCHECKED);
    CheckDlgButton(IDC_CHK_KEEP, BST_UNCHECKED);

    UpdateStatus(L"Ready. Press Start to search the newest repositories and scan their history.");

    CRect client;
    GetClientRect(&client);
    m_baseSize = client.Size();

    SetRunning(false);
    return TRUE;
}

void CGitSearchDlg::OnSysCommand(UINT nID, LPARAM lParam)
{
    if ((nID & 0xFFF0) == IDM_ABOUTBOX)
    {
        CAboutDlg dlgAbout;
        dlgAbout.DoModal();
    }
    else
    {
        CDialogEx::OnSysCommand(nID, lParam);
    }
}

void CGitSearchDlg::OnPaint()
{
    if (IsIconic())
    {
        CPaintDC dc(this);
        SendMessage(WM_ICONERASEBKGND, reinterpret_cast<WPARAM>(dc.GetSafeHdc()), 0);
        int cxIcon = GetSystemMetrics(SM_CXICON);
        int cyIcon = GetSystemMetrics(SM_CYICON);
        CRect rect;
        GetClientRect(&rect);
        int x = (rect.Width() - cxIcon + 1) / 2;
        int y = (rect.Height() - cyIcon + 1) / 2;
        dc.DrawIcon(x, y, m_hIcon);
    }
    else
    {
        CDialogEx::OnPaint();
    }
}

HCURSOR CGitSearchDlg::OnQueryDragIcon()
{
    return static_cast<HCURSOR>(m_hIcon);
}

void CGitSearchDlg::OnGetMinMaxInfo(MINMAXINFO* info)
{
    info->ptMinTrackSize.x = 720;
    info->ptMinTrackSize.y = 480;
    CDialogEx::OnGetMinMaxInfo(info);
}

void CGitSearchDlg::MoveControl(UINT id, int dx, int dy, int dw, int dh)
{
    CWnd* wnd = GetDlgItem(id);
    if (!wnd)
        return;
    CRect rect;
    wnd->GetWindowRect(&rect);
    ScreenToClient(&rect);
    int width = rect.Width() + dw;
    int height = rect.Height() + dh;
    if (width < 1)
        width = rect.Width();
    if (height < 1)
        height = rect.Height();
    wnd->SetWindowPos(nullptr, rect.left + dx, rect.top + dy, width, height, SWP_NOZORDER);
}

void CGitSearchDlg::OnSize(UINT nType, int cx, int cy)
{
    CDialogEx::OnSize(nType, cx, cy);
    if (!m_list.GetSafeHwnd() || m_baseSize.cx == 0)
        return;

    const int dx = cx - m_baseSize.cx;
    const int dy = cy - m_baseSize.cy;

    MoveControl(IDC_LIST, 0, 0, dx, dy);
    MoveControl(IDC_EDIT_LOG, 0, dy, dx, 0);
    MoveControl(IDC_PROGRESS, 0, 0, dx, 0);
    MoveControl(IDC_STATIC_STATUS, 0, 0, dx, 0);
    MoveControl(IDC_EDIT_OUT, 0, 0, dx, 0);
    MoveControl(IDC_BTN_BROWSE, dx, 0, 0, 0);
    MoveControl(IDC_BTN_START, dx, 0, 0, 0);
    MoveControl(IDC_BTN_STOP, dx, 0, 0, 0);
    MoveControl(IDC_BTN_EXPORT, dx, 0, 0, 0);
    MoveControl(IDC_BTN_OPEN, 0, dy, 0, 0);
    MoveControl(IDOK, dx, dy, 0, 0);
}

std::wstring CGitSearchDlg::BuildDefaultQuery() const
{
    CString days;
    GetDlgItemText(IDC_EDIT_DAYS, days);
    int value = _wtoi(days);
    if (value <= 0)
        value = 7;
    return L"created:>" + gs::ToWide(gs::IsoDateUtc(value));
}

std::wstring CGitSearchDlg::DefaultOutputDir() const
{
    wchar_t profile[MAX_PATH] = { 0 };
    if (FAILED(::SHGetFolderPathW(nullptr, CSIDL_MYDOCUMENTS, nullptr, 0, profile)) || profile[0] == 0)
        ::GetTempPathW(MAX_PATH, profile);
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    std::wstring stamp = gs::FormatW(L"%04u%02u%02u-%02u%02u%02u", st.wYear, st.wMonth, st.wDay,
                                     st.wHour, st.wMinute, st.wSecond);
    std::wstring base = profile;
    while (!base.empty() && (base.back() == L'\\' || base.back() == L'/'))
        base.pop_back();
    return base + L"\\GitSearch\\scan-" + stamp;
}

void CGitSearchDlg::OnDaysChanged()
{
    CString query;
    GetDlgItemText(IDC_EDIT_QUERY, query);
    if (query.IsEmpty())
        SetDlgItemText(IDC_EDIT_QUERY, BuildDefaultQuery().c_str());
}

void CGitSearchDlg::SetRunning(bool running)
{
    m_running = running;
    GetDlgItem(IDC_BTN_START)->EnableWindow(!running);
    GetDlgItem(IDC_BTN_STOP)->EnableWindow(running);
    GetDlgItem(IDC_BTN_EXPORT)->EnableWindow(!running && !m_findings.empty());
    GetDlgItem(IDC_EDIT_TOKEN)->EnableWindow(!running);
    GetDlgItem(IDC_EDIT_QUERY)->EnableWindow(!running);
    GetDlgItem(IDC_EDIT_MAX)->EnableWindow(!running);
    GetDlgItem(IDC_EDIT_DAYS)->EnableWindow(!running);
    GetDlgItem(IDC_EDIT_OUT)->EnableWindow(!running);
    GetDlgItem(IDC_BTN_BROWSE)->EnableWindow(!running);
    GetDlgItem(IDC_CHK_VALIDATE)->EnableWindow(!running);
    GetDlgItem(IDC_CHK_SHALLOW)->EnableWindow(!running);
    GetDlgItem(IDC_CHK_KEEP)->EnableWindow(!running);
}

void CGitSearchDlg::UpdateStatus(const std::wstring& text)
{
    SetDlgItemText(IDC_STATIC_STATUS, text.c_str());
}

void CGitSearchDlg::AppendLog(const std::wstring& text)
{
    CString current;
    GetDlgItemText(IDC_EDIT_LOG, current);
    if (current.GetLength() > 200000)
        current = current.Right(150000);
    current += text.c_str();
    current += L"\r\n";
    SetDlgItemText(IDC_EDIT_LOG, current);
    CEdit* edit = static_cast<CEdit*>(GetDlgItem(IDC_EDIT_LOG));
    if (edit)
        edit->SetSel(current.GetLength(), current.GetLength());
}

void CGitSearchDlg::AddFindingRow(const gs::Finding& finding)
{
    const int index = m_list.GetItemCount();
    std::wstring location = finding.file;
    if (finding.line > 0)
        location += L":" + std::to_wstring(finding.line);

    m_list.InsertItem(index, finding.repo.c_str());
    m_list.SetItemText(index, ColSeverity, finding.severity.c_str());
    m_list.SetItemText(index, ColRule, finding.rule.c_str());
    m_list.SetItemText(index, ColSecret, gs::ToWide(finding.secret).c_str());
    m_list.SetItemText(index, ColCommit, finding.commit.substr(0, 8).c_str());
    m_list.SetItemText(index, ColAuthor, finding.author.c_str());
    m_list.SetItemText(index, ColDate, finding.date.c_str());
    m_list.SetItemText(index, ColFile, location.c_str());
    m_list.SetItemText(index, ColValidity, finding.validity.c_str());
}

void CGitSearchDlg::OnStart()
{
    if (m_running)
        return;

    CString token, query, maxText, daysText;
    GetDlgItemText(IDC_EDIT_TOKEN, token);
    GetDlgItemText(IDC_EDIT_QUERY, query);
    GetDlgItemText(IDC_EDIT_MAX, maxText);
    GetDlgItemText(IDC_EDIT_DAYS, daysText);
    CString outDir;

    if (query.IsEmpty())
        query = BuildDefaultQuery().c_str();

    m_pending = gs::ScanOptions();
    m_pending.token = token.GetString();
    m_pending.query = query.GetString();
    m_pending.maxRepos = _wtoi(maxText);
    if (m_pending.maxRepos <= 0)
        m_pending.maxRepos = 100;
    if (m_pending.maxRepos > 1000)
        m_pending.maxRepos = 1000;
    m_pending.daysBack = _wtoi(daysText);
    if (m_pending.daysBack <= 0)
        m_pending.daysBack = 7;
    m_pending.validate = IsDlgButtonChecked(IDC_CHK_VALIDATE) == BST_CHECKED;
    m_pending.shallow = IsDlgButtonChecked(IDC_CHK_SHALLOW) == BST_CHECKED;
    m_pending.keepClones = IsDlgButtonChecked(IDC_CHK_KEEP) == BST_CHECKED;
    m_pending.depth = 1;
    GetDlgItemText(IDC_EDIT_OUT, outDir);
    outDir.Trim();
    m_pending.outDir = outDir.IsEmpty() ? DefaultOutputDir() : outDir.GetString();
    m_outDir = m_pending.outDir;
    SetDlgItemText(IDC_EDIT_OUT, m_outDir.c_str());

    m_findings.clear();
    m_list.DeleteAllItems();
    SetDlgItemText(IDC_EDIT_LOG, L"");
    m_progress.SetPos(0);

    m_engine = std::make_unique<gs::Engine>(
        [this](const std::wstring& text) {
            PostMessage(WM_APP_LOG, 0, reinterpret_cast<LPARAM>(new LogMsg{ text }));
        },
        [this](int done, int total, const std::wstring& text) {
            PostMessage(WM_APP_PROGRESS, 0, reinterpret_cast<LPARAM>(new ProgressMsg{ done, total, text }));
        },
        [this](const gs::Finding& finding) {
            PostMessage(WM_APP_FINDING, 0, reinterpret_cast<LPARAM>(new gs::Finding(finding)));
        });

    SetRunning(true);
    UpdateStatus(L"Searching...");

    m_thread = AfxBeginThread(&CGitSearchDlg::ThreadProc, this, THREAD_PRIORITY_BELOW_NORMAL, 0,
                              CREATE_SUSPENDED);
    if (!m_thread)
    {
        SetRunning(false);
        UpdateStatus(L"Cannot start worker thread.");
        return;
    }
    m_thread->m_bAutoDelete = FALSE;
    m_thread->ResumeThread();
}

UINT AFX_CDECL CGitSearchDlg::ThreadProc(LPVOID param)
{
    auto* dlg = static_cast<CGitSearchDlg*>(param);
    gs::ScanOptions options = dlg->m_pending;
    std::wstring error;
    bool ok = dlg->m_engine && dlg->m_engine->Run(options, &error);
    dlg->PostMessage(WM_APP_DONE, 0, reinterpret_cast<LPARAM>(new DoneMsg{ ok, error }));
    return 0;
}

void CGitSearchDlg::OnStop()
{
    if (m_engine)
        m_engine->Stop();
    UpdateStatus(L"Stopping...");
    GetDlgItem(IDC_BTN_STOP)->EnableWindow(FALSE);
}

void CGitSearchDlg::OnExport()
{
    if (m_findings.empty())
    {
        AfxMessageBox(L"Nothing to export yet.", MB_ICONINFORMATION);
        return;
    }
    if (m_outDir.empty())
        m_outDir = DefaultOutputDir();

    std::wstring csv = m_outDir + L"\\findings.csv";
    std::wstring json = m_outDir + L"\\findings.json";
    std::wstring error;
    bool ok = gs::Engine::ExportCsv(csv, m_findings, &error);
    ok = gs::Engine::ExportJson(json, m_findings, m_engine ? m_engine->Repos() : std::vector<gs::RepoInfo>(), &error) && ok;

    if (!ok)
    {
        AfxMessageBox((L"Export failed: " + error).c_str(), MB_ICONERROR);
        return;
    }
    AppendLog(L"Exported " + csv);
    AppendLog(L"Exported " + json);
    UpdateStatus(L"Exported findings.");
}

void CGitSearchDlg::OnOpenOutput()
{
    if (m_outDir.empty())
        m_outDir = DefaultOutputDir();
    gs::EnsureDirectory(m_outDir);
    ::ShellExecuteW(GetSafeHwnd(), L"open", m_outDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void CGitSearchDlg::OnBrowseOutput()
{
    CString current;
    GetDlgItemText(IDC_EDIT_OUT, current);
    current.Trim();
    if (current.IsEmpty())
        current = DefaultOutputDir().c_str();

    CFileDialog dialog(FALSE, nullptr, current, OFN_HIDEREADONLY | OFN_PATHMUSTEXIST,
                       L"Folder\0*.*\0\0", this);
    dialog.m_ofn.lpstrTitle = L"Choose the output folder";
    if (dialog.DoModal() != IDOK)
        return;

    CString picked = dialog.GetPathName();
    if (picked.IsEmpty())
        return;
    SetDlgItemText(IDC_EDIT_OUT, picked);
}

void CGitSearchDlg::OnListDblClk(NMHDR* header, LRESULT* result)
{
    auto* info = reinterpret_cast<LPNMITEMACTIVATE>(header);
    if (info->iItem >= 0)
    {
        CString secret = m_list.GetItemText(info->iItem, ColSecret);
        SetClipboardText(GetSafeHwnd(), secret.GetString());
        UpdateStatus(L"Secret copied to clipboard.");
    }
    *result = 0;
}

void CGitSearchDlg::OnListCustomDraw(NMHDR* header, LRESULT* result)
{
    auto* draw = reinterpret_cast<LPNMLVCUSTOMDRAW>(header);
    switch (draw->nmcd.dwDrawStage)
    {
    case CDDS_PREPAINT:
        *result = CDRF_NOTIFYITEMDRAW;
        return;
    case CDDS_ITEMPREPAINT:
    {
        CString severity = m_list.GetItemText((int)draw->nmcd.dwItemSpec, ColSeverity);
        draw->clrText = SeverityColor(severity.GetString());
        *result = CDRF_DODEFAULT;
        return;
    }
    default:
        *result = CDRF_DODEFAULT;
    }
}

LRESULT CGitSearchDlg::OnProgressMessage(WPARAM, LPARAM lParam)
{
    std::unique_ptr<ProgressMsg> msg(reinterpret_cast<ProgressMsg*>(lParam));
    if (!msg)
        return 0;
    if (msg->total > 0)
    {
        m_progress.SetPos((int)((long long)msg->done * 100 / msg->total));
        UpdateStatus(gs::FormatW(L"[%d/%d] %s", msg->done, msg->total, msg->text.c_str()));
    }
    else
    {
        UpdateStatus(msg->text);
    }
    return 0;
}

LRESULT CGitSearchDlg::OnFindingMessage(WPARAM, LPARAM lParam)
{
    std::unique_ptr<gs::Finding> finding(reinterpret_cast<gs::Finding*>(lParam));
    if (!finding)
        return 0;
    m_findings.push_back(*finding);
    AddFindingRow(*finding);
    return 0;
}

LRESULT CGitSearchDlg::OnLogMessage(WPARAM, LPARAM lParam)
{
    std::unique_ptr<LogMsg> msg(reinterpret_cast<LogMsg*>(lParam));
    if (msg)
        AppendLog(msg->text);
    return 0;
}

LRESULT CGitSearchDlg::OnDoneMessage(WPARAM, LPARAM lParam)
{
    std::unique_ptr<DoneMsg> msg(reinterpret_cast<DoneMsg*>(lParam));

    if (m_thread)
    {
        ::WaitForSingleObject(m_thread->m_hThread, 10000);
        delete m_thread;
        m_thread = nullptr;
    }

    SetRunning(false);
    m_progress.SetPos(0);

    if (msg && !msg->ok && !msg->error.empty())
    {
        AppendLog(L"ERROR: " + msg->error);
        UpdateStatus(L"Failed: " + msg->error);
        if (!m_closing)
            AfxMessageBox(msg->error.c_str(), MB_ICONERROR);
    }
    else
    {
        UpdateStatus(gs::FormatW(L"Finished. %zu findings. Output: %s", m_findings.size(), m_outDir.c_str()));
    }

    if (m_closing)
        EndDialog(IDOK);
    return 0;
}

void CGitSearchDlg::OnClose()
{
    if (m_running)
    {
        m_closing = true;
        if (m_engine)
            m_engine->Stop();
        UpdateStatus(L"Stopping, please wait...");
        return;
    }
    EndDialog(IDOK);
}

void CGitSearchDlg::OnCancel()
{
    OnClose();
}
