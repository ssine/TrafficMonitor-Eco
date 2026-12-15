// Build with an x64 Windows SDK, C++17 and assertions enabled.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <cassert>
#include <utility>
#include "../TrafficMonitor/TrayNotifications.h"
#include "../TrafficMonitor/InterfaceTable.h"

namespace {
const auto ui = GetCurrentThreadId();
HANDLE entered, releaseShell;
std::vector<std::pair<DWORD, std::wstring>> calls;

BOOL WINAPI SlowShell(DWORD action, PNOTIFYICONDATAW data)
{
    assert(GetCurrentThreadId() != ui);
    calls.emplace_back(action, data->szTip);
    if (calls.size() == 1)
    {
        SetEvent(entered);
        assert(WaitForSingleObject(releaseShell, 3000) == WAIT_OBJECT_0);
    }
    if (action == NIM_MODIFY)
        assert(data->uFlags == NIF_TIP);
    return TRUE;
}

void CheckTray()
{
    entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    releaseShell = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.uFlags = NIF_TIP | NIF_ICON | NIF_MESSAGE;
    TrayNotifications queue(SlowShell);
    auto tip = [&](const wchar_t* text) {
        wcscpy_s(icon.szTip, text);
        queue.UpdateTip(icon);
    };
    tip(L"hidden");
    queue.Submit(NIM_ADD, icon);
    assert(WaitForSingleObject(entered, 3000) == WAIT_OBJECT_0);
    tip(L"stale");
    queue.Submit(NIM_DELETE, icon);
    tip(L"hidden again");
    queue.Submit(NIM_ADD, icon);
    for (int i=0; i<100; ++i)
        tip(std::to_wstring(i).c_str());
    tip(L"99");
    wcscpy_s(icon.szTip, L"mutated");
    SetEvent(releaseShell);
    queue.Stop();
    assert(calls.size()==4);
    assert(calls[0].first==NIM_ADD && calls[1].first==NIM_DELETE && calls[2].first==NIM_ADD);
    assert(calls[3].first==NIM_MODIFY && calls[3].second==L"99");
    CloseHandle(entered);
    CloseHandle(releaseShell);
}

int attempts;
DWORD WINAPI NetworkChange(PMIB_IFTABLE table, PULONG bytes, BOOL)
{
    ++attempts;
    if (attempts <= 2)
    {
        *bytes += sizeof(MIB_IFROW);
        return ERROR_INSUFFICIENT_BUFFER;
    }
    assert(*bytes >= offsetof(MIB_IFTABLE,table) + 3*sizeof(MIB_IFROW));
    table->dwNumEntries=3;
    table->table[2].dwIndex=23;
    table->table[2].dwDescrLen=MAXLEN_IFDESCR;
    table->table[2].bDescr[MAXLEN_IFDESCR-1]='x';
    return NO_ERROR;
}

void CheckInterfaces()
{
    InterfaceTable rows;
    auto p=rows.Read(NetworkChange);
    assert(p && attempts==3 && p->table[2].dwIndex==23);
    assert(p->table[2].bDescr[MAXLEN_IFDESCR-1]==0);
    assert(!rows.Read([](PMIB_IFTABLE t,PULONG,BOOL)->DWORD {
        t->dwNumEntries=900; return NO_ERROR;
    }));
    assert(!rows.Read([](PMIB_IFTABLE,PULONG,BOOL)->DWORD {return ERROR_NOT_SUPPORTED;}));
    assert(!rows.Read([](PMIB_IFTABLE t,PULONG,BOOL)->DWORD {t->dwNumEntries=0; return NO_ERROR;}));
    assert(rows.Read(NetworkChange));
}
}
int main()
{
    CheckTray();
    CheckInterfaces();
}
