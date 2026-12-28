// GitSearchDlg.h : header file
#pragma once

#include "Core.h"
#include "Engine.h"

#include <memory>
#include <vector>

#define WM_APP_PROGRESS (WM_APP + 1)
#define WM_APP_FINDING  (WM_APP + 2)
#define WM_APP_LOG      (WM_APP + 3)
#define WM_APP_DONE     (WM_APP + 4)

struct ProgressMsg
{
    int done = 0;
    int total = 0;
    std::wstring text;
};

struct LogMsg
{
    std::wstring text;
};

struct DoneMsg
{
    bool ok = false;
    std::wstring error;
};

// CGitSearchDlg dialog
class CGitSearchDlg : public CDialogEx
{
public:
    CGitSearchDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_GITSEARCH_DIALOG };
#endif

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();

    afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
    afx_msg void OnPaint();
    afx_msg HCURSOR OnQueryDragIcon();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* info);
    afx_msg void OnStart();
    afx_msg void OnStop();
    afx_msg void OnExport();
    afx_msg    void OnOpenOutput();
    void OnBrowseOutput();
    afx_msg void OnClose();
    afx_msg void OnCancel();
    afx_msg void OnDaysChanged();
    afx_msg void OnListDblClk(NMHDR* header, LRESULT* result);
    afx_msg void OnListCustomDraw(NMHDR* header, LRESULT* result);
    afx_msg LRESULT OnProgressMessage(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnFindingMessage(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnLogMessage(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnDoneMessage(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    static UINT AFX_CDECL ThreadProc(LPVOID param);

    void SetRunning(bool running);
    void AppendLog(const std::wstring& text);
    void AddFindingRow(const gs::Finding& finding);
    void UpdateStatus(const std::wstring& text);
    void CopySelection();
    std::wstring BuildDefaultQuery() const;
    std::wstring DefaultOutputDir() const;
    void MoveControl(UINT id, int dx, int dy, int dw, int dh);

    HICON m_hIcon = nullptr;
    CListCtrl m_list;
    CProgressCtrl m_progress;
    std::unique_ptr<gs::Engine> m_engine;
    CWinThread* m_thread = nullptr;
    gs::ScanOptions m_pending;
    std::vector<gs::Finding> m_findings;
    std::wstring m_outDir;
    CSize m_baseSize;
    bool m_running = false;
    bool m_closing = false;
};
