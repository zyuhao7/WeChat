#include "CSession.h"
#include "MsgHeader.h"
#include "CServer.h"
#include <iostream>
#include <json/json.h>
#include <json/value.h>
#include <json/reader.h>
#include "RedisMgr.h"
using namespace std;

namespace
{
// A file is relayed as thousands of chunk frames. Their base64 bodies would dwarf every other
// log line, so those keep only a one-line summary per frame.
bool IsFileChunkMsg(int msg_id)
{
    return msg_id == ID_FILE_MSG_REQ || msg_id == ID_NOTIFY_FILE_MSG_REQ;
}

short MsgIdOf(const shared_ptr<MsgNode>& node)
{
    short msg_id = 0;
    memcpy(&msg_id, node->_data, HEAD_ID_LEN);
    return boost::asio::detail::socket_ops::network_to_host_short(msg_id);
}
} // namespace

CSession::CSession(CServer* server, drogon::WebSocketConnectionPtr conn)
    : _conn(conn),
      _server(server),
      _closed(false),
      _cleaned(false),
      _user_uid(0)
{
    boost::uuids::uuid a_uuid = boost::uuids::random_generator()();
    _session_id = boost::uuids::to_string(a_uuid);
    _last_heartbeat = std::time(nullptr);
}

CSession::~CSession()
{
    std::cout << "~CSession destruct" << std::endl;
}

std::string& CSession::GetSessionId()
{
    return _session_id;
}

void CSession::SetUserId(int uid)
{
    _user_uid = uid;
}

int CSession::GetUserId()
{
    return _user_uid;
}

void CSession::Send(std::string msg, short msg_id)
{
    if (!IsSendableBodyLen(msg.length()))
    {
        std::cout << "session: " << _session_id << " drop oversize msg " << msg_id << ", len " << msg.length() << std::endl;
        return;
    }
    SendFrame(make_shared<SendNode>(msg.c_str(), static_cast<short>(msg.length()), msg_id));
}

void CSession::Send(char* msg, short max_length, short msgid)
{
    if (max_length < 0 || !IsSendableBodyLen(static_cast<std::size_t>(max_length)))
    {
        std::cout << "session: " << _session_id << " drop invalid msg " << msgid << ", len " << max_length << std::endl;
        return;
    }
    SendFrame(make_shared<SendNode>(msg, max_length, msgid));
}

void CSession::SendFrame(const std::shared_ptr<SendNode>& node)
{
    auto conn = _conn.lock();
    if (!conn)
        return;

    const short msg_id = MsgIdOf(node);
    if (IsFileChunkMsg(msg_id))
        cout << "send file chunk, msg id " << msg_id << ", len " << node->_total_len - HEAD_TOTAL_LEN << endl;
    else
        cout << "send data " << node->_data + HEAD_TOTAL_LEN << endl;

    // the four-byte frame header stays inside the WebSocket binary message
    std::string frame(node->_data, node->_total_len);
    conn->send(frame, drogon::WebSocketMessageType::Binary);
}

void CSession::Close()
{
    if (_closed.exchange(true))
        return;
    auto conn = _conn.lock();
    if (conn)
        conn->shutdown(drogon::CloseCode::kNormalClosure);
}

std::shared_ptr<CSession> CSession::SharedSelf()
{
    return shared_from_this();
}

void CSession::NotifyOffline(int uid)
{
    Json::Value rtvalue;
    rtvalue["error"] = ErrorCodes::Success;
    rtvalue["uid"] = uid;

    std::string return_str = rtvalue.toStyledString();

    Send(return_str, ID_NOTIFY_OFF_LINE_REQ);
    return;
}

bool CSession::IsHeartbeatExpired(std::time_t& now)
{
    double diff_sec = std::difftime(now, _last_heartbeat);
    if (diff_sec > 300)
    {
        std::cout << "heartbeat expired, session id is  " << _session_id << endl;
        return true;
    }

    return false;
}

void CSession::UpdateHeartbeat()
{
    time_t now = std::time(nullptr);
    _last_heartbeat = now;
}

void CSession::DealExceptionSesseion()
{
    // the timer, the close callback and gRPC can all reach the same drop; only the first
    // one may clear the Redis keys and the session table entry
    if (_cleaned.exchange(true))
        return;

    auto self = shared_from_this();
    int uid = _user_uid;
    // never logged in: no redis state to clean, and "lock_0" must not be contended by every anonymous drop
    if (uid == 0)
    {
        _server->ClearSession(_session_id);
        return;
    }
    // lock and clear the session
    auto uid_str = std::to_string(uid);
    auto lock_key = LOCK_PREFIX + uid_str;
    auto identifier = RedisMgr::GetInstance()->acquireLock(lock_key, LOCK_TIME_OUT, ACQUIRE_TIME_OUT);
    Defer defer([identifier, lock_key, self, this]() {
        _server->ClearSession(_session_id);
        RedisMgr::GetInstance()->releaseLock(lock_key, identifier);
    });

    if (identifier.empty())
        return;

    std::string redis_session_id = "";
    auto b_success = RedisMgr::GetInstance()->Get(USER_SESSION_PREFIX + uid_str, redis_session_id);
    if (!b_success)
        return;
    if (redis_session_id != _session_id)
    {
        // means the client logged in on another server
        return;
    }
    RedisMgr::GetInstance()->Del(USER_SESSION_PREFIX + uid_str);
    // clear the user login info
    RedisMgr::GetInstance()->Del(USERIPPREFIX + uid_str);
}

LogicNode::LogicNode(shared_ptr<CSession> session, shared_ptr<RecvNode> recvnode)
    : _session(session),
      _recvnode(recvnode)
{
}
