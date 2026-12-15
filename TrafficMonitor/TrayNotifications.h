#pragma once
#include <condition_variable>
#include <deque>
#include <string>
#include <mutex>
#include <thread>

// Shell_NotifyIcon can synchronously wait for Explorer. The thread which owns
// the window embedded in Explorer must never be its caller. One serial worker
// preserves add/remove/balloon ordering even when Explorer restarts.
class TrayNotifications
{
public:
    using Notify = BOOL (WINAPI*)(DWORD, PNOTIFYICONDATAW);
    explicit TrayNotifications(Notify notify = ::Shell_NotifyIconW)
        : m_notify(notify), m_thread(&TrayNotifications::Run, this) {}

    ~TrayNotifications() { Stop(); }

    void Submit(DWORD action, const NOTIFYICONDATAW& data)
    {
        {
            std::lock_guard<std::mutex> guard(m_lock);
            if (m_stopping || (action == NIM_DELETE && !m_visible))
                return;
            // A lifecycle change supersedes any unprocessed tooltip.
            DropTip();
            m_pending.push_back({action, data});
            m_visible = action != NIM_DELETE;
            m_lastTip.clear();
        }
        m_ready.notify_one();
    }

    void UpdateTip(const NOTIFYICONDATAW& data)
    {
        {
            std::lock_guard<std::mutex> guard(m_lock);
            if (m_stopping || !m_visible || m_lastTip == data.szTip)
                return;
            DropTip();
            auto tip = data;
            tip.uFlags = NIF_TIP;
            m_pending.push_back({NIM_MODIFY, tip});
            m_lastTip = tip.szTip;
        }
        m_ready.notify_one();
    }

    // Called only after the dialog and its embedded child have closed.
    // Keep the icon handles alive until the last outstanding call returns.
    void Stop()
    {
        {
            std::lock_guard<std::mutex> guard(m_lock);
            m_stopping = true;
        }
        m_ready.notify_one();
        if (m_thread.joinable())
            m_thread.join();
    }

private:
    struct Request
    {
        DWORD action;
        NOTIFYICONDATAW data;
        bool IsTip() const { return action == NIM_MODIFY && data.uFlags == NIF_TIP; }
    };

    void DropTip()
    {
        if (!m_pending.empty() && m_pending.back().IsTip())
            m_pending.pop_back();
    }

    void Run()
    {
        for (;;)
        {
            Request request;
            {
                std::unique_lock<std::mutex> guard(m_lock);
                m_ready.wait(guard, [this] { return m_stopping || !m_pending.empty(); });
                if (m_pending.empty())
                    return;
                request = m_pending.front();
                m_pending.pop_front();
            }
            // Never hold the queue lock across a shell call.
            if (!m_notify(request.action, &request.data) && request.IsTip())
            {
                std::lock_guard<std::mutex> guard(m_lock);
                if (m_lastTip == request.data.szTip)
                    m_lastTip.clear(); // Allow the next timer tick to retry.
            }
        }
    }

    const Notify m_notify;
    std::mutex m_lock;
    std::condition_variable m_ready;
    std::deque<Request> m_pending;
    std::wstring m_lastTip;
    bool m_stopping{};
    bool m_visible{};
    std::thread m_thread;
};
