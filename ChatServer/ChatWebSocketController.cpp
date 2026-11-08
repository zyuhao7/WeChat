#include "ChatWebSocketController.h"
#include <iostream>
#include "CServer.h"
#include "CSession.h"
#include "LogicSystem.h"
#include "MsgHeader.h"
#include "const.h"

using namespace std;
using drogon::WebSocketConnectionPtr;
using drogon::WebSocketMessageType;

namespace
{
bool IsFileChunkMsg(int msg_id)
{
    return msg_id == ID_FILE_MSG_REQ || msg_id == ID_NOTIFY_FILE_MSG_REQ;
}
} // namespace

void ChatWebSocketController::handleNewConnection(const HttpRequestPtr&,
                                                  const WebSocketConnectionPtr& conn)
{
    auto session = make_shared<CSession>(CServer::GetInstance().get(), conn);
    CServer::GetInstance()->AddSession(session);
    // the connection owns the session; the session only keeps a weak reference back
    conn->setContext(session);
}

void ChatWebSocketController::handleNewMessage(const WebSocketConnectionPtr& conn,
                                               std::string&& message,
                                               const WebSocketMessageType& type)
{
    // a text or control message cannot carry a chat frame
    if (type != WebSocketMessageType::Binary)
        return;

    if (message.size() < HEAD_TOTAL_LEN || message.size() > HEAD_TOTAL_LEN + MAX_LENGTH)
    {
        cout << "invalid ws message size " << message.size() << endl;
        conn->shutdown(drogon::CloseCode::kViolation);
        return;
    }

    short msg_id = 0;
    memcpy(&msg_id, message.data(), HEAD_ID_LEN);
    msg_id = boost::asio::detail::socket_ops::network_to_host_short(msg_id);
    short msg_len = 0;
    memcpy(&msg_len, message.data() + HEAD_ID_LEN, HEAD_DATA_LEN);
    msg_len = boost::asio::detail::socket_ops::network_to_host_short(msg_len);

    // both fields index into buffers downstream, and one WebSocket message must carry
    // exactly one complete frame
    if (!IsValidMsgHeader(msg_id, msg_len) ||
        static_cast<size_t>(msg_len) + HEAD_TOTAL_LEN != message.size())
    {
        cout << "invalid msg header, id [" << msg_id << "] len [" << msg_len
             << "] size [" << message.size() << "]" << endl;
        conn->shutdown(drogon::CloseCode::kViolation);
        return;
    }

    auto session = conn->getContext<CSession>();
    if (!session)
    {
        conn->shutdown(drogon::CloseCode::kViolation);
        return;
    }

    auto recv_node = make_shared<RecvNode>(msg_len, msg_id);
    memcpy(recv_node->_data, message.data() + HEAD_TOTAL_LEN, msg_len);
    recv_node->_cur_len = msg_len;

    if (IsFileChunkMsg(msg_id))
        cout << "receive file chunk, msg id " << msg_id << ", len " << recv_node->_cur_len << endl;
    else
        cout << "receive data is" << recv_node->_data << std::endl;

    // refresh the session heartbeat time
    session->UpdateHeartbeat();

    // check for an invalid connection (for example one cleared by a concurrent kick)
    if (!CServer::GetInstance()->CheckValid(session->GetSessionId()))
    {
        session->Close();
        return;
    }

    // deliver the message to the message queue here
    LogicSystem::GetInstance()->PostMsgToQue(make_shared<LogicNode>(session, recv_node));
}

void ChatWebSocketController::handleConnectionClosed(const WebSocketConnectionPtr& conn)
{
    auto session = conn->getContext<CSession>();
    if (session)
        session->DealExceptionSesseion();
    conn->clearContext();
}
