#ifndef USERDATA_H
#define USERDATA_H
#include <QString>
#include <memory>
#include <QDebug>
#include <QJsonArray>
#include <QStringList>
#include <vector>
#include <QJsonObject>
#include "global.h"

class SearchInfo
{
public:
    SearchInfo(int uid, QString name, QString nick, QString desc, int sex, QString icon);
    int _uid;
    QString _name;
    QString _nick;
    QString _desc;
    int _sex;
    QString _icon;
};

// the requester's info
class AddFriendApply
{
public:
    AddFriendApply(int from_uid, QString name, QString desc,
                   QString icon, QString nick, int sex);
    int _from_uid;
    QString _name;
    QString _desc;
    QString _icon;
    QString _nick;
    int _sex;
};

// locally stored friend-apply info, used to manage apply records
struct ApplyInfo
{
    ApplyInfo(int uid, QString name, QString desc,
              QString icon, QString nick, int sex, int status)
        : _uid(uid), _name(name), _desc(desc),
          _icon(icon), _nick(nick), _sex(sex), _status(status) {}

    ApplyInfo(std::shared_ptr<AddFriendApply> addinfo)
        : _uid(addinfo->_from_uid), _name(addinfo->_name),
          _desc(addinfo->_desc), _icon(addinfo->_icon),
          _nick(addinfo->_nick), _sex(addinfo->_sex),
          _status(0)
    {
    }
    void SetIcon(QString head)
    {
        _icon = head;
    }
    int _uid;
    QString _name;
    QString _desc;
    QString _icon;
    QString _nick;
    int _sex;
    int _status;
};

struct AuthInfo
{
    AuthInfo(int uid, QString name,
             QString nick, QString icon, int sex)
        : _uid(uid), _name(name), _nick(nick), _icon(icon),
          _sex(sex) {}
    int _uid;
    QString _name;
    QString _nick;
    QString _icon;
    int _sex;
};

struct AuthRsp
{
    AuthRsp(int peer_uid, QString peer_name,
            QString peer_nick, QString peer_icon, int peer_sex)
        : _uid(peer_uid), _name(peer_name), _nick(peer_nick),
          _icon(peer_icon), _sex(peer_sex)
    {
    }

    int _uid;
    QString _name;
    QString _nick;
    QString _icon;
    int _sex;
};

struct TextChatData;

struct FriendInfo
{
    FriendInfo(int uid, QString name, QString nick, QString icon,
               int sex, QString desc, QString back, QString last_msg = "")
        : _uid(uid),
          _name(name), _nick(nick), _icon(icon), _sex(sex), _desc(desc),
          _back(back), _last_msg(last_msg) {}

    FriendInfo(std::shared_ptr<AuthInfo> auth_info)
        : _uid(auth_info->_uid),
          _name(auth_info->_name), _nick(auth_info->_nick), _icon(auth_info->_icon),
          _sex(auth_info->_sex) {}

    FriendInfo(std::shared_ptr<AuthRsp> auth_rsp)
        : _uid(auth_rsp->_uid),
          _name(auth_rsp->_name), _nick(auth_rsp->_nick), _icon(auth_rsp->_icon),
          _sex(auth_rsp->_sex) {}

    void AppendChatMsgs(const std::vector<std::shared_ptr<TextChatData>> text_vec);

    int _uid;
    QString _name;
    QString _nick;
    QString _icon;
    int _sex;
    QString _desc;
    QString _back;
    QString _last_msg;
    std::vector<std::shared_ptr<TextChatData>> _chat_msgs;
    bool _history_loaded = false;   // the newest history page was requested
    bool _history_loading = false;  // a history request is in flight
    bool _history_has_more = false; // older pages can still be fetched
};

struct UserInfo
{
    UserInfo(int uid, QString name, QString nick, QString icon, int sex, QString last_msg = "", QString desc = "")
        : _uid(uid), _name(name), _nick(nick), _icon(icon), _sex(sex), _last_msg(last_msg), _desc(desc) {}

    UserInfo(std::shared_ptr<AuthInfo> auth)
        : _uid(auth->_uid), _name(auth->_name), _nick(auth->_nick),
          _icon(auth->_icon), _sex(auth->_sex), _last_msg("") {}

    UserInfo(int uid, QString name, QString icon)
        : _uid(uid), _name(name), _nick(name), _icon(icon),
          _sex(0), _last_msg("")
    {
    }

    UserInfo(std::shared_ptr<AuthRsp> auth)
        : _uid(auth->_uid), _name(auth->_name), _nick(auth->_nick),
          _icon(auth->_icon), _sex(auth->_sex), _last_msg("") {}

    UserInfo(std::shared_ptr<SearchInfo> search_info)
        : _uid(search_info->_uid), _name(search_info->_name), _nick(search_info->_nick),
          _icon(search_info->_icon), _sex(search_info->_sex), _last_msg("")
    {
    }

    UserInfo(std::shared_ptr<FriendInfo> friend_info)
        : _uid(friend_info->_uid), _name(friend_info->_name), _nick(friend_info->_nick),
          _icon(friend_info->_icon), _sex(friend_info->_sex), _last_msg("")
    {
        _chat_msgs = friend_info->_chat_msgs;
    }

    void SetIcon(QString icon)
    {
        _icon = icon;
    }

    int _uid;
    QString _name;
    QString _nick;
    QString _icon;
    int _sex;
    QString _last_msg;
    QString _desc;
    std::vector<std::shared_ptr<TextChatData>> _chat_msgs;
};

struct TextChatData
{
    TextChatData(QString msg_id, QString msg_content, int fromuid, int touid, QString msg_type = "text")
        : _msg_id(msg_id), _msg_content(msg_content), _from_uid(fromuid), _to_uid(touid), _msg_type(msg_type)
    {
    }
    QString _msg_id;
    QString _msg_content;
    int _from_uid;
    int _to_uid;
    QString _msg_type; // "text" / "voice"; a local file message uses "file"
    qint64 _file_size = 0;
    QString _local_path; // where the file landed, empty until a transfer finishes
    qint64 _seq = 0;     // database id once the history was loaded; 0 means local-only
    int _duration_ms = 0;
};

inline bool IsMediaKind(const QString& type)
{
    return type == QStringLiteral("voice");
}

inline bool IsValidMediaFileName(const QString& name)
{
    if (name.isEmpty() || name.toUtf8().size() > MAX_FILE_NAME_BYTES)
        return false;
    if (name == QStringLiteral(".") || name == QStringLiteral(".."))
        return false;
    for (QChar c : name)
    {
        const ushort u = c.unicode();
        if (u < 0x20 || u == 0x7f || u == '/' || u == '\\' || u == ':')
            return false;
    }
    return true;
}

inline bool IsValidMediaExtension(const QString& type, const QString& ext)
{
    static const QStringList voice_exts = {QStringLiteral("ogg"), QStringLiteral("wav"),
                                           QStringLiteral("mp3"), QStringLiteral("m4a")};
    if (!IsMediaKind(type))
        return false;
    return voice_exts.contains(ext.toLower());
}

// Shared by the live 1019 path and the 1029 history path so both reject the same frames.
inline bool ParseTextChatItem(const QJsonObject& obj, int from_uid, int to_uid,
                              std::shared_ptr<TextChatData>& out)
{
    const QString msgid = obj.value(QStringLiteral("msgid")).toString();
    const QString content = obj.value(QStringLiteral("content")).toString();
    if (msgid.isEmpty() || msgid.toUtf8().size() > 64 || content.toUtf8().size() > 2048)
        return false;

    QString type = obj.value(QStringLiteral("type")).toString();
    if (type.isEmpty())
        type = QStringLiteral("text");
    if (type != QStringLiteral("text") && !IsMediaKind(type))
        return false;

    auto msg = std::make_shared<TextChatData>(msgid, content, from_uid, to_uid, type);
    if (type == QStringLiteral("text"))
    {
        out = std::move(msg);
        return true;
    }
    if (content.isEmpty())
        return false;

    const QJsonObject meta = obj.value(QStringLiteral("meta")).toObject();
    if (meta.value(QStringLiteral("fileid")).toString() != msgid)
        return false;
    const QString name = meta.value(QStringLiteral("name")).toString();
    if (!IsValidMediaFileName(name))
        return false;

    const qint64 size = static_cast<qint64>(meta.value(QStringLiteral("size")).toDouble());
    const int duration_ms = meta.value(QStringLiteral("duration_ms")).toInt();

    if (size <= 0 || size > MEDIA_VOICE_MAX_BYTES || duration_ms <= 0 ||
        duration_ms > MEDIA_VOICE_MAX_MS)
        return false;

    msg->_file_size = size;
    msg->_duration_ms = duration_ms;
    out = std::move(msg);
    return true;
}

struct TextChatMsg
{
    TextChatMsg(int fromuid, int touid, QJsonArray arrays)
        : _to_uid(touid),
          _from_uid(fromuid)
    {
        for (auto msg_data : arrays)
        {
            auto msg_obj = msg_data.toObject();
            std::shared_ptr<TextChatData> msg_ptr;
            if (!ParseTextChatItem(msg_obj, fromuid, touid, msg_ptr))
            {
                qWarning() << "drop malformed chat item" << msg_obj.value("msgid").toString();
                continue;
            }
            _chat_msgs.push_back(msg_ptr);
        }
    }
    int _to_uid;
    int _from_uid;
    std::vector<std::shared_ptr<TextChatData>> _chat_msgs;
};

struct ChatHistoryRsp
{
    int _peer_uid = 0;
    bool _has_more = false; // an older page exists before the first returned message
    bool _failed = false;   // the request failed, so loading flags must be rolled back
    std::vector<std::shared_ptr<TextChatData>> _chat_msgs;
};

#endif
