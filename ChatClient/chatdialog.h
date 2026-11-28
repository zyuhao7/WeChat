#ifndef CHATDIALOG_H
#define CHATDIALOG_H
#include "global.h"
#include "statewidget.h"
#include "userdata.h"
#include "statelabel.h"
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QList>
#include <QListWidgetItem>
#include <memory>

namespace Ui
{
class ChatDialog;
}

class ChatDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ChatDialog(QWidget* parent = nullptr);
    ~ChatDialog();

protected:
    bool eventFilter(QObject* watch, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void handleGlobalMousePress(QMouseEvent* event);
    void CloseFindDlg();
    void UpdateChatMsg(std::vector<std::shared_ptr<TextChatData>> msgdata); // update the chat history

private:
    void ShowSearch(bool bsearch = false);
    void AddLBGroup(StateWidget* lb);
    void addChatUserList();
    void loadMoreChatUser();
    void loadMoreConUser();
    void ClearLabelState(StateWidget* lb);
    void SetSelectChatItem(int uid = 0);
    void SetSelectChatPage(int uid = 0);
    void LoadChatHistory(int peer_uid);
    void LoadOlderChatHistory(int peer_uid);
    void MergeChatHistory(std::shared_ptr<ChatHistoryRsp> rsp);
    void AppendIncomingMsgs(int from_uid, std::vector<std::shared_ptr<TextChatData>> msgs);
    void ChooseAvatar();

    Ui::ChatDialog* ui;
    ChatUIMode _mode;  // control sidebar switching
    ChatUIMode _state; // the same mode can have different states
    bool _b_loading;
    QList<StateWidget*> _lb_list;
    QWidget* _last_widget;
    QMap<int, QListWidgetItem*> _chat_items_added;
    int _cur_chat_uid;
    QTimer* _timer;
    QHash<int, bool> _history_request_older; // peer uid -> the in-flight page is an older one

public slots:
    void slot_loading_chat_user();
    void slot_loading_contact_user();
    void slot_side_chat();
    void slot_side_contact();

    void slot_show_search(bool show);
    void slot_text_changed(const QString& str); // the search box content changed
    void slot_focus_out();                      // the search box lost focus

    void slot_switch_apply_friend_page();
    void slot_apply_friend(std::shared_ptr<AddFriendApply>);
    void slot_add_auth_friend(std::shared_ptr<AuthInfo> auth_info);
    void slot_auth_rsp(std::shared_ptr<AuthRsp> auth_rsp);

    void slot_jump_chat_item(std::shared_ptr<SearchInfo> si);
    void slot_jump_chat_item_from_infopage(std::shared_ptr<UserInfo> user_info);
    void slot_friend_info_page(std::shared_ptr<UserInfo> user_info);

    void slot_item_clicked(QListWidgetItem* item);
    ;
    void slot_text_chat_msg(std::shared_ptr<TextChatMsg> msg);              // handle the received chat message
    void slot_chat_history(std::shared_ptr<ChatHistoryRsp> rsp);            // merge stored messages
    void slot_load_more_history();                                          // the view scrolled to the top
    void slot_append_send_chat_msg(std::shared_ptr<TextChatData> msg_data); // append the sent message

    // a file never arrives as a message: the transfer manager reports the chunk stream and
    // the dialog turns its first and last events into a chat-list entry
    void slot_file_recv_started(QString file_id, int from_uid, QString name, qint64 size, QString kind);
    void slot_file_recv_finished(QString file_id, int from_uid, QString name, QString path,
                                 QString kind);
};

#endif // CHATDIALOG_H
