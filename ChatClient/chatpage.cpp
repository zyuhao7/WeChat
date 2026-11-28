#include "chatpage.h"
#include "ui_chatpage.h"
#include "chatitembase.h"
#include <QStyleOption>
#include <QPainter>
#include "chatitembase.h"
#include "textbubble.h"
#include "picturebubble.h"
#include "messagetextedit.h"
#include "usermgr.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include "tcpmgr.h"
#include "filebubble.h"
#include "filetransfermgr.h"
#include "mediabubble.h"
#include "mediarecorder.h"
#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QTimer>
#include <QUuid>
#include "ElaMessageBar.h"

namespace
{
// WSLg advertises a phantom input but exposes no ALSA devices; QMediaRecorder then never
// reaches StoppedState, so capture is unavailable and the file picker is the only safe path.
bool CaptureDeviceAvailable()
{
    // WSLg exposes audio only through a PulseAudio socket, without /dev/snd
    return QFileInfo::exists(QStringLiteral("/dev/snd")) || qEnvironmentVariableIsSet("PULSE_SERVER");
}
} // namespace

ChatPage::ChatPage(QWidget* parent)
    : QWidget(parent),
      ui(new Ui::ChatPage)
{
    ui->setupUi(this);
    ui->send_btn->setAccent(QColor(0x0A, 0x84, 0xFF));

    // set the icon style
    ui->emo_lb->SetState("normal", "hover", "press", "normal", "hover", "press");
    ui->file_lb->SetState("normal", "hover", "press", "normal", "hover", "press");
    ui->voice_lb->SetState("normal", "hover", "press", "normal", "hover", "press");
    ui->emo_lb->SetIcons(ElaIconType::FaceSmile, ElaIconType::FaceSmile, 20);
    ui->file_lb->SetIcons(ElaIconType::Paperclip, ElaIconType::Paperclip, 20);
    ui->voice_lb->SetIcons(ElaIconType::Microphone, ElaIconType::Microphone, 20);

    // add the Enter-to-send-message signal
    connect(ui->chatEdit, &MessageTextEdit::send, this, &ChatPage::on_send_btn_clicked);
    connect(ui->file_lb, &ClickedLabel::clicked, this, &ChatPage::on_file_lb_clicked);
    connect(ui->voice_lb, &ClickedLabel::clicked, this, &ChatPage::on_voice_lb_clicked);
    connect(ui->chat_data_list, &ChatView::sig_reached_top, this, &ChatPage::sig_load_more_history);
    connect(TcpMgr::GetInstance().get(), &TcpMgr::sig_text_chat_rsp, this,
            &ChatPage::OnTextChatRsp);

    // no device or an unsupported encoder: importing a file is the fallback path
    ui->voice_lb->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(ui->voice_lb, &QWidget::customContextMenuRequested, this,
            [this](const QPoint&) { ImportVoice(); });

    // a message typed while the socket is down would be dropped silently, so hold the draft back
    connect(TcpMgr::GetInstance().get(), &TcpMgr::sig_reconnecting, this, [this](int, int) {
        _reconnecting = true;
        ui->send_btn->setEnabled(false);
    });
    connect(TcpMgr::GetInstance().get(), &TcpMgr::sig_reconnected, this, [this]() {
        _reconnecting = false;
        ui->send_btn->setEnabled(true);
    });
    connect(TcpMgr::GetInstance().get(), &TcpMgr::sig_reconnect_failed, this, [this]() {
        _reconnecting = false;
    });
}

ChatPage::~ChatPage()
{
    delete ui;
}

void ChatPage::SetUserInfo(std::shared_ptr<UserInfo> user_info)
{
    _user_info = user_info;
    // set the UI display
    ui->title_lb->setText(_user_info->_name);
    ui->chat_data_list->removeAllItem();
    _file_bubbles.clear();
    _file_msgs.clear();
    _media_msgs.clear();
    _rendered_ids.clear();
    for (auto& msg : user_info->_chat_msgs)
    {
        AppendChatMsg(msg);
    }
}

void ChatPage::AppendChatMsg(std::shared_ptr<TextChatData> msg)
{
    if (!msg)
        return;

    if (!msg->_msg_id.isEmpty() && _rendered_ids.contains(msg->_msg_id))
    {
        // the chunk stream and the metadata notification can arrive in either order; the
        // second one only fills in the missing fields
        auto existing = _media_msgs.find(msg->_msg_id);
        if (existing != _media_msgs.end())
        {
            MergeMediaInfo(existing.value(), msg);
            auto bubble = _voice_bubbles.find(msg->_msg_id);
            if (bubble != _voice_bubbles.end())
                bubble.value()->setDuration(existing.value()->_duration_ms);
        }
        return;
    }

    if (auto* item = MakeChatItem(msg))
    {
        ui->chat_data_list->appendChatItem(item);
        if (!msg->_msg_id.isEmpty())
            _rendered_ids.insert(msg->_msg_id);
    }
}

void ChatPage::PrependChatMsgs(const std::vector<std::shared_ptr<TextChatData>>& msgs)
{
    QList<QWidget*> items;
    for (const auto& msg : msgs)
    {
        if (auto* item = MakeChatItem(msg))
        {
            items.append(item);
            if (!msg->_msg_id.isEmpty())
                _rendered_ids.insert(msg->_msg_id);
        }
    }
    ui->chat_data_list->prependChatItems(items);
}

ChatItemBase* ChatPage::MakeChatItem(std::shared_ptr<TextChatData> msg)
{
    auto self_info = UserMgr::GetInstance()->GetUserInfo();
    if (!msg || !self_info)
        return nullptr;

    ChatRole role = msg->_from_uid == self_info->_uid ? ChatRole::Self : ChatRole::Other;
    ChatItemBase* pChatItem = new ChatItemBase(role);
    if (role == ChatRole::Self)
    {
        pChatItem->setUserName(self_info->_name);
        pChatItem->setUserIcon(QPixmap(self_info->_icon));
    }
    else
    {
        auto friend_info = UserMgr::GetInstance()->GetFriendById(msg->_from_uid);
        if (friend_info == nullptr)
        {
            delete pChatItem;
            return nullptr;
        }

        pChatItem->setUserName(friend_info->_name);
        pChatItem->setUserIcon(QPixmap(friend_info->_icon));
    }

    pChatItem->setWidget(MakeBubble(role, msg));
    return pChatItem;
}

QWidget* ChatPage::MakeBubble(ChatRole role, std::shared_ptr<TextChatData> msg)
{
    if (msg->_msg_type == QStringLiteral("voice"))
        return AddVoiceBubble(role, msg);
    if (msg->_msg_type != "file")
        return new TextBubble(role, msg->_msg_content);

    return AddFileBubble(role, msg);
}

VoiceBubble* ChatPage::AddVoiceBubble(ChatRole role, std::shared_ptr<TextChatData> msg)
{
    const bool is_self = role == ChatRole::Self;
    QString path = msg->_local_path;
    if (path.isEmpty() || !QFileInfo::exists(path))
    {
        path = FileTransferMgr::MediaCachePath(is_self, msg->_msg_id, msg->_msg_content,
                                               msg->_msg_type);
        if (!path.isEmpty() && QFileInfo::exists(path))
            msg->_local_path = path;
        else
            path.clear();
    }

    auto* bubble = new VoiceBubble(role, msg->_duration_ms);
    if (!path.isEmpty())
    {
        bubble->setPath(path);
        bubble->setStatus(is_self ? QStringLiteral("已发送 · 点击播放")
                                  : QStringLiteral("已接收 · 点击播放"));
    }
    else
    {
        bubble->setStatus(is_self ? QStringLiteral("文件已删除") : QStringLiteral("未接收"));
    }

    connect(bubble, &VoiceBubble::sig_activated, this,
            [this, bubble](VoiceBubble*) { StopOtherVoice(bubble); });

    _voice_bubbles.insert(msg->_msg_id, bubble);
    _media_msgs.insert(msg->_msg_id, msg);
    return bubble;
}

void ChatPage::MergeMediaInfo(const std::shared_ptr<TextChatData>& existing,
                              const std::shared_ptr<TextChatData>& incoming)
{
    if (!existing || !incoming)
        return;
    if (existing->_msg_content.isEmpty())
        existing->_msg_content = incoming->_msg_content;
    if (existing->_duration_ms <= 0)
        existing->_duration_ms = incoming->_duration_ms;
    if (existing->_file_size <= 0)
        existing->_file_size = incoming->_file_size;
    if (existing->_local_path.isEmpty())
        existing->_local_path = incoming->_local_path;
}

FileBubble* ChatPage::AddFileBubble(ChatRole role, std::shared_ptr<TextChatData> msg)
{
    auto* bubble = new FileBubble(role, msg->_msg_content, msg->_file_size);
    if (!msg->_local_path.isEmpty())
    {
        bubble->setPath(msg->_local_path);
        bubble->setStatus(role == ChatRole::Self ? QStringLiteral("已发送 · 点击打开")
                                                 : QStringLiteral("已保存 · 点击打开"));
    }
    else if (role == ChatRole::Self)
        bubble->setStatus(QStringLiteral("已发送"));
    else
        bubble->setStatus(QStringLiteral("未接收"));

    _file_bubbles.insert(msg->_msg_id, bubble);
    _file_msgs.insert(msg->_msg_id, msg);
    return bubble;
}

void ChatPage::UpdateFileProgress(const QString& file_id, int percent)
{
    auto voice = _voice_bubbles.find(file_id);
    if (voice != _voice_bubbles.end())
    {
        voice.value()->setStatus(QStringLiteral("传输中 %1%").arg(percent));
        return;
    }

    auto it = _file_bubbles.find(file_id);
    if (it != _file_bubbles.end())
        it.value()->setStatus(QStringLiteral("传输中 %1%").arg(percent));
}

void ChatPage::UpdateFileFinished(const QString& file_id, const QString& path)
{
    auto media = _voice_bubbles.find(file_id);
    if (media != _voice_bubbles.end())
    {
        auto msg = _media_msgs.value(file_id);
        const bool is_self = msg != nullptr && UserMgr::GetInstance()->GetUserInfo() != nullptr &&
                             msg->_from_uid == UserMgr::GetInstance()->GetUserInfo()->_uid;
        const QString final_path = path.isEmpty() && msg != nullptr ? msg->_local_path : path;
        if (msg != nullptr && !final_path.isEmpty())
            msg->_local_path = final_path;

        if (!final_path.isEmpty())
        {
            media.value()->setPath(final_path);
            media.value()->setStatus(is_self ? QStringLiteral("已发送 · 点击播放")
                                             : QStringLiteral("已接收 · 点击播放"));
        }
        else
        {
            media.value()->setStatus(is_self ? QStringLiteral("已发送") : QStringLiteral("未接收"));
        }
        return;
    }

    auto bubble = _file_bubbles.find(file_id);
    if (bubble == _file_bubbles.end())
        return;
    auto msg = _file_msgs.value(file_id);
    const bool is_self = msg != nullptr && msg->_from_uid == UserMgr::GetInstance()->GetUserInfo()->_uid;
    bubble.value()->setPath(path);
    bubble.value()->setStatus(is_self ? QStringLiteral("已发送 · 点击打开")
                                      : QStringLiteral("已保存 · 点击打开"));
    // the history entry is shared, so the path survives a reopen of the chat
    if (msg != nullptr)
        msg->_local_path = path;
}

void ChatPage::UpdateFileFailed(const QString& file_id, const QString& reason)
{
    Q_UNUSED(reason);
    auto media = _voice_bubbles.find(file_id);
    if (media != _voice_bubbles.end())
    {
        auto msg = _media_msgs.value(file_id);
        const bool is_self = msg != nullptr && UserMgr::GetInstance()->GetUserInfo() != nullptr &&
                             msg->_from_uid == UserMgr::GetInstance()->GetUserInfo()->_uid;
        media.value()->setStatus(is_self ? QStringLiteral("未发送") : QStringLiteral("接收失败"));
        return;
    }

    auto it = _file_bubbles.find(file_id);
    if (it != _file_bubbles.end())
        it.value()->setFailed(reason);
}

void ChatPage::UpdateMediaWaiting(const QString& file_id)
{
    auto bubble = _voice_bubbles.find(file_id);
    if (bubble == _voice_bubbles.end() || !bubble.value()->path().isEmpty())
        return;
    const QString status = bubble.value()->statusText();
    if (status.isEmpty() || status == QStringLiteral("未接收"))
        bubble.value()->setStatus(QStringLiteral("等待接收"));
}

void ChatPage::StopOtherVoice(VoiceBubble* keep)
{
    for (auto* bubble : _voice_bubbles)
    {
        if (bubble == keep)
            continue;
        bubble->stopPlayback();
    }
}

void ChatPage::on_file_lb_clicked()
{
    if (_user_info == nullptr)
        return;
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("选择要发送的文件"));
    if (!files.isEmpty())
        ui->chatEdit->insertFileFromUrl(files);
}

void ChatPage::on_voice_lb_clicked()
{
    if (_user_info == nullptr)
        return;
    if (!CaptureDeviceAvailable() || QMediaDevices::defaultAudioInput().isNull())
    {
        ShowMediaError(QStringLiteral("当前环境无法录音，请选择语音文件"));
        ImportVoice();
        return;
    }

    MediaCaptureDialog dialog(this);
    if (dialog.exec() == QDialog::Accepted)
        SendVoiceMessage(dialog.path(), dialog.durationMs());
    else if (dialog.recordingFailed())
    {
        ShowMediaError(QStringLiteral("录制失败：%1，请选择语音文件发送").arg(dialog.errorMessage()));
        ImportVoice();
    }
}

void ChatPage::ImportVoice()
{
    if (_user_info == nullptr)
        return;

    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("选择语音文件"), QString(),
                                                      QStringLiteral("语音 (*.ogg *.wav *.mp3 *.m4a)"));
    if (path.isEmpty())
        return;

    const QFileInfo info(path);
    if (!IsValidMediaExtension(QStringLiteral("voice"), info.suffix().toLower()))
    {
        ShowMediaError(QStringLiteral("语音文件格式不支持"));
        return;
    }
    if (!info.exists() || info.size() <= 0 || info.size() > MEDIA_VOICE_MAX_BYTES)
    {
        ShowMediaError(QStringLiteral("语音文件超过大小限制"));
        return;
    }

    // an imported file has no trustworthy duration, so read it before accepting the send
    const int duration_ms = ProbeMediaDurationMs(path);
    if (duration_ms <= 0)
    {
        ShowMediaError(QStringLiteral("无法读取语音时长"));
        return;
    }
    if (duration_ms > MEDIA_VOICE_MAX_MS)
    {
        ShowMediaError(QStringLiteral("语音时长超出限制"));
        return;
    }

    SendVoiceMessage(path, duration_ms);
}

void ChatPage::SendVoiceMessage(const QString& path, int duration_ms)
{
    if (_user_info == nullptr)
        return;
    auto self_info = UserMgr::GetInstance()->GetUserInfo();
    if (!self_info)
        return;
    if (_reconnecting)
    {
        ShowMediaError(QStringLiteral("连接已断开，正在重连，消息未发送"));
        return;
    }

    const QFileInfo source(path);
    const QString ext = source.suffix().toLower();
    if (!source.exists() || source.size() <= 0 ||
        !IsValidMediaExtension(QStringLiteral("voice"), ext))
    {
        ShowMediaError(QStringLiteral("语音文件无效"));
        return;
    }
    if (source.size() > MEDIA_VOICE_MAX_BYTES)
    {
        ShowMediaError(QStringLiteral("语音文件超过大小限制"));
        return;
    }
    if (duration_ms <= 0 || duration_ms > MEDIA_VOICE_MAX_MS)
    {
        ShowMediaError(QStringLiteral("语音时长超出限制"));
        return;
    }

    const QString msgid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString display_name = QStringLiteral("voice-%1.%2")
                                     .arg(QDateTime::currentDateTime().toString(
                                              QStringLiteral("yyyyMMdd-HHmmss")),
                                          ext);
    const QString outgoing =
        FileTransferMgr::MediaCachePath(true, msgid, display_name, QStringLiteral("voice"));
    if (outgoing.isEmpty() || !QDir().mkpath(QFileInfo(outgoing).absolutePath()))
    {
        ShowMediaError(QStringLiteral("无法保存语音文件"));
        return;
    }

    // a recording is ours and lives in the temp dir; an imported file stays where the user
    // put it
    const bool is_temp = source.absolutePath() == QDir::tempPath();
    if (!(is_temp && QFile::rename(path, outgoing)))
    {
        if (!QFile::copy(path, outgoing))
        {
            QFile::remove(outgoing);
            ShowMediaError(QStringLiteral("无法保存语音文件"));
            return;
        }
        if (is_temp)
            QFile::remove(path);
    }

    const QFileInfo stored(outgoing);
    auto msg = std::make_shared<TextChatData>(msgid, display_name, self_info->_uid,
                                              _user_info->_uid, QStringLiteral("voice"));
    msg->_file_size = stored.size();
    msg->_local_path = outgoing;
    msg->_duration_ms = duration_ms;

    if (auto* bubble = AddVoiceBubble(ChatRole::Self, msg))
        bubble->setStatus(QStringLiteral("发送中"));
    emit sig_append_send_chat_msg(msg);

    QJsonObject meta;
    meta["fileid"] = msgid;
    meta["name"] = display_name;
    meta["size"] = static_cast<double>(stored.size());
    meta["duration_ms"] = duration_ms;

    QJsonObject item;
    item["msgid"] = msgid;
    item["content"] = display_name;
    item["type"] = QStringLiteral("voice");
    item["meta"] = meta;

    QJsonArray array;
    array.append(item);

    QJsonObject root;
    root["fromuid"] = self_info->_uid;
    root["touid"] = _user_info->_uid;
    root["text_array"] = array;
    const QByteArray jsonData = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (jsonData.size() > 2048)
    {
        if (auto bubble = _voice_bubbles.find(msgid); bubble != _voice_bubbles.end())
            bubble.value()->setStatus(QStringLiteral("发送失败"));
        ShowMediaError(QStringLiteral("语音信息超过单帧限制"));
        return;
    }

    _pending_media.insert(msgid, msg);
    // a lost reply must not leave the bubble waiting forever
    QTimer::singleShot(10000, this, [this, msgid]() {
        auto it = _pending_media.find(msgid);
        if (it == _pending_media.end())
            return;
        _pending_media.erase(it);
        auto bubble = _voice_bubbles.find(msgid);
        if (bubble != _voice_bubbles.end())
            bubble.value()->setStatus(QStringLiteral("发送失败"));
    });

    emit TcpMgr::GetInstance() -> sig_send_data(ReqId::ID_TEXT_CHAT_MSG_REQ, jsonData);
}

void ChatPage::OnTextChatRsp(int error, const QJsonArray& text_array)
{
    if (error == ErrorCodes::SUCCESS)
    {
        for (const auto& value : text_array)
        {
            const QString msgid = value.toObject().value(QStringLiteral("msgid")).toString();
            auto it = _pending_media.find(msgid);
            if (it == _pending_media.end())
                continue;
            auto msg = it.value();
            _pending_media.erase(it);

            QString send_error;
            const QString sent = FileTransferMgr::GetInstance()->SendMedia(
                msg->_to_uid, msg->_local_path, msgid, msg->_msg_type, &send_error);
            auto bubble = _voice_bubbles.find(msgid);
            if (bubble != _voice_bubbles.end())
                bubble.value()->setStatus(sent.isEmpty()
                                              ? QStringLiteral("发送失败")
                                              : QStringLiteral("传输中 0%"));
        }
        return;
    }

    if (_pending_media.isEmpty())
        return;

    // the failure reply carries no echoed item, and every pending item was waiting on this
    // acknowledgement, so none of them can start its chunk stream
    for (auto it = _pending_media.begin(); it != _pending_media.end(); ++it)
    {
        auto bubble = _voice_bubbles.find(it.key());
        if (bubble != _voice_bubbles.end())
            bubble.value()->setStatus(QStringLiteral("发送失败"));
    }
    _pending_media.clear();
}

void ChatPage::ShowMediaError(const QString& text)
{
    ElaMessageBar::warning(ElaMessageBarType::TopRight, QStringLiteral("媒体消息"), text, 3000,
                           this);
}

void ChatPage::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QStyleOption opt;
    opt.initFrom(this);
    QPainter p(this);
    style()->drawPrimitive(QStyle::PE_Widget, &opt, &p, this);
}

void ChatPage::on_send_btn_clicked()
{
    if (_user_info == nullptr)
    {
        qDebug() << "friend_info is empty";
        return;
    }

    if (_reconnecting)
    {
        // keep the draft: the socket is down, so sending now would look delivered but go nowhere
        ElaMessageBar::warning(ElaMessageBarType::TopRight, QStringLiteral("未发送"),
                               QStringLiteral("连接已断开，正在重连，消息未发送"), 3000, this);
        return;
    }

    auto user_info = UserMgr::GetInstance()->GetUserInfo();
    auto pTextEdit = ui->chatEdit;
    ChatRole role = ChatRole::Self;
    QString userName = user_info->_name;
    QString userIcon = user_info->_icon;

    const QVector<MsgInfo>& msgList = pTextEdit->getMsgList();
    QJsonObject textObj;
    QJsonArray textArray;
    int txt_size = 0;
    for (int i = 0; i < msgList.size(); ++i)
    {
        // skip if the message body exceeds the max length
        if (msgList[i].content.length() > 1024)
            continue;

        QString type = msgList[i].msgFlag;
        ChatItemBase* pChatItem = new ChatItemBase(role);

        pChatItem->setUserName(userName);
        pChatItem->setUserIcon(QPixmap(userIcon));

        QWidget* pBubble = nullptr;
        if (type == "text")
        {
            QUuid uuid = QUuid::createUuid();
            QString uuidString = uuid.toString();

            pBubble = new TextBubble(role, msgList[i].content);
            // send the accumulated messages and reset.
            if (txt_size + msgList[i].content.length() > 1024)
            {
                textObj["fromuid"] = user_info->_uid;
                textObj["touid"] = _user_info->_uid;
                textObj["text_array"] = textArray;
                QJsonDocument doc(textObj);
                QByteArray jsonData = doc.toJson(QJsonDocument::Compact);
                // // send and clear the previously accumulated text list
                txt_size = 0;
                textArray = QJsonArray();
                textObj = QJsonObject();

                emit TcpMgr::GetInstance() -> sig_send_data(ReqId::ID_TEXT_CHAT_MSG_REQ, jsonData);
            }

            // bind the bubble to the uid so delivery can be marked once the network replies
            //  _bubble_map[uuidString] = pBubble;
            txt_size += msgList[i].content.length();
            QJsonObject obj;
            QByteArray utf8Message = msgList[i].content.toUtf8();
            obj["content"] = QString::fromUtf8(utf8Message);
            obj["msgid"] = uuidString;
            textArray.append(obj);

            // trigger a signal to update the local chat history
            auto txt_msg = std::make_shared<TextChatData>(uuidString, obj["content"].toString(),
                                                          user_info->_uid, _user_info->_uid);

            emit sig_append_send_chat_msg(txt_msg);
        }
        else if (type == "image")
        {
            pBubble = new PictureBubble(QPixmap(msgList[i].content), role);
        }
        else if (type == "file")
        {
            const QString path = msgList[i].content;
            const QFileInfo info(path);
            QString send_error;
            const QString file_id =
                FileTransferMgr::GetInstance()->SendFile(_user_info->_uid, path, &send_error);

            auto file_msg = std::make_shared<TextChatData>(file_id, info.fileName(), user_info->_uid,
                                                           _user_info->_uid, "file");
            file_msg->_local_path = path;
            file_msg->_file_size = info.size();

            if (file_id.isEmpty())
            {
                // rejected before a byte went out; the manager already emitted the reason
                auto* bubble = new FileBubble(role, info.fileName(), info.size());
                bubble->setFailed(send_error.isEmpty() ? QStringLiteral("发送失败") : send_error);
                pChatItem->setWidget(bubble);
                ui->chat_data_list->appendChatItem(pChatItem);
                continue;
            }

            auto* bubble = AddFileBubble(role, file_msg);
            bubble->setPath(path);
            bubble->setStatus(QStringLiteral("传输中 0%"));
            pChatItem->setWidget(bubble);
            ui->chat_data_list->appendChatItem(pChatItem);
            emit sig_append_send_chat_msg(file_msg);
            continue;
        }
        // :) add the bubble to the chat page
        if (pBubble != nullptr)
        {
            pChatItem->setWidget(pBubble);
            ui->chat_data_list->appendChatItem(pChatItem);
        }
    }

    if (textArray.isEmpty())
        return;

    qDebug() << "textArray is " << textArray;
    // send to the server
    textObj["text_array"] = textArray;
    textObj["fromuid"] = user_info->_uid;
    textObj["touid"] = _user_info->_uid;
    QJsonDocument doc(textObj);
    QByteArray jsonData = doc.toJson(QJsonDocument::Compact);
    // send and clear the previously accumulated text list
    txt_size = 0;
    textArray = QJsonArray();
    textObj = QJsonObject();
    // send the TCP request to the chat server
    emit TcpMgr::GetInstance() -> sig_send_data(ReqId::ID_TEXT_CHAT_MSG_REQ, jsonData);
}

void ChatPage::clearItems()
{
    ui->chat_data_list->removeAllItem();
}
