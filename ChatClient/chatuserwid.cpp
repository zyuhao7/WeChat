#include "chatuserwid.h"
#include "liquidglass.h"
#include "ui_chatuserwid.h"

namespace
{
QString PreviewText(const std::shared_ptr<TextChatData>& msg)
{
    if (!msg)
        return QString();
    if (msg->_msg_type == QStringLiteral("voice"))
        return QStringLiteral("[语音] ") + FormatDuration(msg->_duration_ms);
    if (msg->_msg_type == QStringLiteral("file"))
        return QStringLiteral("[文件] ") + msg->_msg_content;
    return msg->_msg_content;
}
} // namespace

ChatUserWid::ChatUserWid(QWidget* parent)
    : ListItemBase(parent),
      ui(new Ui::ChatUserWid)
{
    ui->setupUi(this);
    SetItemType(ListItemType::CHAT_USER_ITEM);
    ui->red_point->raise();
    ui->red_point->setPixmap(QPixmap(":/res/red_point.png"));
    ui->red_point->setScaledContents(true);
    ShowRedPoint(false);
}

ChatUserWid::~ChatUserWid()
{
    delete ui;
}

QSize ChatUserWid::sizeHint() const
{
    return QSize(250, 70);
}

void ChatUserWid::SetInfo(std::shared_ptr<UserInfo> user_info)
{
    _user_info = user_info;
    // load the image
    QPixmap pixmap(_user_info->_icon);

    // set the image to auto-scale
    ui->icon_lb->setPixmap(roundedPixmap(pixmap, ui->icon_lb->size(), 12));
    ui->icon_lb->setScaledContents(true);

    ui->user_name_lb->setText(_user_info->_name);
    ui->user_chat_lb->setText(_user_info->_last_msg);
}

void ChatUserWid::SetInfo(std::shared_ptr<FriendInfo> friend_info)
{
    _user_info = std::make_shared<UserInfo>(friend_info);
    // load the image
    QPixmap pixmap(_user_info->_icon);

    // set the image to auto-scale
    ui->icon_lb->setPixmap(roundedPixmap(pixmap, ui->icon_lb->size(), 12));
    ui->icon_lb->setScaledContents(true);

    ui->user_name_lb->setText(_user_info->_name);
    ui->user_chat_lb->setText(_user_info->_last_msg);
}

void ChatUserWid::ShowRedPoint(bool bshow)
{

    if (bshow)
        ui->red_point->show();
    else
        ui->red_point->show();
}

std::shared_ptr<UserInfo> ChatUserWid::GetUserInfo()
{
    return _user_info;
}

void ChatUserWid::UpdateLastMsg(std::vector<std::shared_ptr<TextChatData>> msgs)
{
    QString last_msg = "";
    for (auto& msg : msgs)
    {
        // the preview names the media or file instead of showing its opaque internal id
        last_msg = PreviewText(msg);
        _user_info->_chat_msgs.push_back(msg);
    }

    _user_info->_last_msg = last_msg;
    ui->user_chat_lb->setText(_user_info->_last_msg);
}

void ChatUserWid::RefreshLastMsg()
{
    if (!_user_info || _user_info->_chat_msgs.empty())
        return;

    const auto& msg = _user_info->_chat_msgs.back();
    _user_info->_last_msg = PreviewText(msg);
    ui->user_chat_lb->setText(_user_info->_last_msg);
}
