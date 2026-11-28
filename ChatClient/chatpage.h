#ifndef CHATPAGE_H
#define CHATPAGE_H

#include <QWidget>
#include <QHash>
#include <QJsonArray>
#include <QMap>
#include <QSet>
#include "global.h"
#include "userdata.h"

namespace Ui
{
class ChatPage;
}

class FileBubble;
class VoiceBubble;
class ChatItemBase;

class ChatPage : public QWidget
{
    Q_OBJECT

public:
    explicit ChatPage(QWidget* parent = nullptr);
    ~ChatPage();
    void SetUserInfo(std::shared_ptr<UserInfo> user_info);
    void AppendChatMsg(std::shared_ptr<TextChatData> msg);
    void PrependChatMsgs(const std::vector<std::shared_ptr<TextChatData>>& msgs);
    // a transfer whose chat is open learns its percentage and then its final path without
    // rebuilding the history
    void UpdateFileProgress(const QString& file_id, int percent);
    void UpdateFileFinished(const QString& file_id, const QString& path);
    void UpdateFileFailed(const QString& file_id, const QString& reason);
    void UpdateMediaWaiting(const QString& file_id);

protected:
    void paintEvent(QPaintEvent* event);

private slots:
    void on_send_btn_clicked();
    void on_file_lb_clicked();
    void on_voice_lb_clicked();
    void OnTextChatRsp(int error, const QJsonArray& text_array);

private:
    void clearItems();
    ChatItemBase* MakeChatItem(std::shared_ptr<TextChatData> msg);
    QWidget* MakeBubble(ChatRole role, std::shared_ptr<TextChatData> msg);
    FileBubble* AddFileBubble(ChatRole role, std::shared_ptr<TextChatData> msg);
    VoiceBubble* AddVoiceBubble(ChatRole role, std::shared_ptr<TextChatData> msg);
    void MergeMediaInfo(const std::shared_ptr<TextChatData>& existing,
                        const std::shared_ptr<TextChatData>& incoming);
    void SendVoiceMessage(const QString& path, int duration_ms);
    void ImportVoice();
    void StopOtherVoice(VoiceBubble* keep);
    void ShowMediaError(const QString& text);
    Ui::ChatPage* ui;
    std::shared_ptr<UserInfo> _user_info;
    bool _reconnecting = false;
    QMap<QString, QWidget*> _bubble_map;
    QHash<QString, FileBubble*> _file_bubbles;                // keyed by file id
    QHash<QString, std::shared_ptr<TextChatData>> _file_msgs; // so the path can stick
    QHash<QString, VoiceBubble*> _voice_bubbles;              // keyed by message id
    QHash<QString, std::shared_ptr<TextChatData>> _media_msgs;
    QHash<QString, std::shared_ptr<TextChatData>> _pending_media; // waiting for 1018
    QSet<QString> _rendered_ids;
signals:
    void sig_append_send_chat_msg(std::shared_ptr<TextChatData> msg);
    void sig_load_more_history(); // the view reached the oldest loaded message
};

#endif // CHATPAGE_H
