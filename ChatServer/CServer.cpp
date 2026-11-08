#include "CServer.h"
#include <drogon/drogon.h>
#include <iostream>
#include "UserMgr.h"
#include "RedisMgr.h"
#include "ConfigMgr.h"

CServer::CServer()
{
}

CServer::~CServer()
{
    cout << "Server destruct" << endl;
}

void CServer::AddSession(const std::shared_ptr<CSession>& session)
{
    lock_guard<mutex> lock(_mutex);
    _sessions.insert(make_pair(session->GetSessionId(), session));
}

// // remove the session by its id and unlink the user from the session
void CServer::ClearSession(const std::string& session_id)
{
    shared_ptr<CSession> session;
    int uid = 0;
    {
        lock_guard<mutex> lock(_mutex);
        auto it = _sessions.find(session_id);
        if (it == _sessions.end())
        {
            return;
        }
        session = it->second;
        uid = session->GetUserId();
        _sessions.erase(it);
    }

    // the table erase above is what makes this run once; Close() is idempotent as well
    session->Close();

    // Redis round trips below must not run under _mutex, which every read callback takes
    // unlink the user from the session
    UserMgr::GetInstance()->RmvUserSession(uid, session_id);

    // a logged-in session leaving frees up one slot on this node
    if (uid != 0)
    {
        auto self_name = ConfigMgr::Inst()["SelfServer"]["Name"];
        RedisMgr::GetInstance()->DecreaseCount(self_name);
    }
}

shared_ptr<CSession> CServer::GetSession(std::string uid)
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _sessions.find(uid);
    if (it != _sessions.end())
        return it->second;
    return nullptr;
}

bool CServer::CheckValid(std::string uid)
{
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _sessions.find(uid);
    if (it != _sessions.end())
        return true;
    return false;
}

void CServer::on_timer()
{
    std::vector<std::shared_ptr<CSession>> _expired_sessions;
    int session_count = 0;
    // lock and iterate
    std::map<std::string, shared_ptr<CSession>> sessions_copy;
    {
        lock_guard<mutex> lock(_mutex);
        sessions_copy = _sessions;
    }

    time_t now = std::time(nullptr);
    for (auto it = sessions_copy.begin(); it != sessions_copy.end(); it++)
    {
        auto b_expired = it->second->IsHeartbeatExpired(now);
        if (b_expired)
        {
            // closing the connection also triggers the close callback
            it->second->Close();
            // collect expired info
            _expired_sessions.push_back(it->second);
            continue;
        }
        // LOGIN_COUNT tracks logged-in users (login increments, ClearSession decrements),
        // so anonymous connections must not be counted here either
        if (it->second->GetUserId() != 0)
            session_count++;
    }

    // set the session count
    auto& cfg = ConfigMgr::Inst();
    auto self_name = cfg["SelfServer"]["Name"];
    auto count_str = std::to_string(session_count);
    RedisMgr::GetInstance()->HSet(LOGIN_COUNT, self_name, count_str);

    // handle expired sessions separately to avoid deadlock
    for (auto& session : _expired_sessions)
    {
        session->DealExceptionSesseion();
    }
}

void CServer::StartTimer()
{
    _timer_id = drogon::app().getLoop()->runEvery(60.0, [this]() {
        on_timer();
    });
}

void CServer::StopTimer()
{
    if (_timer_id != 0)
    {
        drogon::app().getLoop()->invalidateTimer(_timer_id);
        _timer_id = 0;
    }
}
