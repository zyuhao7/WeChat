#pragma once
#include "Singleton.h"
#include "CSession.h"
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
using namespace std;

class CServer : public Singleton<CServer>
{
    friend class Singleton<CServer>;

public:
    ~CServer();
    void ClearSession(const std::string& session_id);
    void AddSession(const std::shared_ptr<CSession>& session);

    // uid session
    shared_ptr<CSession> GetSession(std::string);
    bool CheckValid(std::string);
    void StartTimer();
    void StopTimer();

private:
    CServer();
    void on_timer();
    std::map<std::string, shared_ptr<CSession>> _sessions;
    std::mutex _mutex;
    uint64_t _timer_id = 0;
};
