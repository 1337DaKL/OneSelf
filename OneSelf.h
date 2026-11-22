// OneSelf.h : lớp ứng dụng.

#pragma once

#ifndef __AFXWIN_H__
    #error "include 'pch.h' before including this file for PCH"
#endif

#include "Resource.h"
#include "Core/Services/CoreHost.h"

class COneSelfApp : public CWinAppEx {
public:
    COneSelfApp();

    BOOL InitInstance() override;
    int  ExitInstance() override;
    int  DoMessageBox(LPCTSTR lpszPrompt, UINT nType, UINT nIDPrompt) override;   // hộp thoại hỏi cỡ lớn

    one::CoreHost& Core() { return m_core; }
    void RequestRestart() { m_restartOnExit = true; }

    afx_msg void OnAppAbout();
    DECLARE_MESSAGE_MAP()

private:
    static bool ActivateRunningInstance(ULONG_PTR instanceKey);

    one::CoreHost m_core;
    HANDLE        m_hInstanceMutex = nullptr;
    bool          m_comInitialized = false;
    ULONG_PTR     m_gdiplusToken = 0;
    bool          m_restartOnExit = false;
};

extern COneSelfApp theApp;
