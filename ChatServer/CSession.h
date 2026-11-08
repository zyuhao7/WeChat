#pragma once
#include <boost/uuid/uuid_io.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <drogon/WebSocketConnection.h>
#include <atomic>
#include <ctime>
#include <memory>
#include <string>
#include "const.h"
#include "MsgNode.h"
using namespace std;

class CServer;
class LogicSystem;

class CSession : public std::enable_shared_from_this<CSession>
{
public:
    CSession(CServer* server, drogon::WebSocketConnectionPtr conn = nullptr);
    ~CSession();
    std::string& GetSessionId();
    void SetUserId(int uid);
    int GetUserId();
    void Send(char* msg, short max_length, short msgid);
    void Send(std::string msg, short msgid);
    void Close();
    std::shared_ptr<CSession> SharedSelf();

    void NotifyOffline(int uid);               // notify the user of going offline
    bool IsHeartbeatExpired(std::time_t& now); // check whether the heartbeat expired
    void UpdateHeartbeat();                    // update the heartbeat
    void DealExceptionSesseion();              // handle the exception connection

private:
    void SendFrame(const std::shared_ptr<SendNode>& node);

    // the connection owns the session through its context; a strong reference here would
    // keep both alive forever
    std::weak_ptr<drogon::WebSocketConnection> _conn;
    std::string _session_id;
    CServer* _server;
    std::atomic<bool> _closed;
    std::atomic<bool> _cleaned;
    std::atomic<int> _user_uid;
    // time of the last received data
    std::atomic<time_t> _last_heartbeat;
};

class LogicNode
{
    friend class LogicSystem;

public:
    LogicNode(shared_ptr<CSession> session, shared_ptr<RecvNode> recvnode);

private:
    shared_ptr<CSession> _session;
    shared_ptr<RecvNode> _recvnode;
};
