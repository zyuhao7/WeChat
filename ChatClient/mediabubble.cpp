#include "mediabubble.h"

#include <QAudioOutput>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QMediaPlayer>
#include <QMouseEvent>
#include <QTimer>
#include <QUrl>

#include "ElaIcon.h"

namespace
{
// A voice clip's bubble width hints at its length, the way WeChat's does; the range keeps the
// shortest clip tappable and the longest from crowding the chat column.
const int VOICE_MIN_WIDTH = 96;
const int VOICE_MAX_WIDTH = 250;
const int VOICE_PULSE_MS = 420;
const int VOICE_ICON_PX = 20;
} // namespace

VoiceBubble::VoiceBubble(ChatRole role, int duration_ms, QWidget* parent)
    : BubbleFrame(role, parent),
      _role(role),
      _duration_ms(duration_ms),
      _ink(role == ChatRole::Self ? QColor(QStringLiteral("#FFFFFF"))
                                  : QColor(QStringLiteral("#1C1C1E")))
{
    _icon = new QLabel(this);
    _duration_lb = new QLabel(this);
    _status_lb = new QLabel(this);
    _icon->setFixedSize(VOICE_ICON_PX, VOICE_ICON_PX);

    QFont duration_font(QStringLiteral("Microsoft YaHei"));
    duration_font.setPointSize(10);
    _duration_lb->setFont(duration_font);
    _status_lb->setFont(duration_font);

    auto* row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    if (role == ChatRole::Self)
    {
        row->addStretch();
        row->addWidget(_status_lb);
        row->addWidget(_duration_lb);
        row->addWidget(_icon);
    }
    else
    {
        row->addWidget(_icon);
        row->addWidget(_duration_lb);
        row->addWidget(_status_lb);
        row->addStretch();
    }
    auto* frame_layout = qobject_cast<QHBoxLayout*>(layout());
    frame_layout->addLayout(row);

    const QString muted = role == ChatRole::Self ? QStringLiteral("#DDEEFF")
                                                 : QStringLiteral("#7A7A7A");
    _status_lb->setStyleSheet(QStringLiteral("color:%1;").arg(muted));
    _duration_lb->setStyleSheet(QStringLiteral("color:%1;").arg(_ink.name()));

    setCursor(Qt::PointingHandCursor);
    RefreshLook();
}

VoiceBubble::~VoiceBubble()
{
    if (_pulse != nullptr)
        _pulse->stop();
    if (_player != nullptr)
        _player->stop();
}

void VoiceBubble::setDuration(int duration_ms)
{
    if (duration_ms <= 0 || duration_ms == _duration_ms)
        return;
    _duration_ms = duration_ms;
    RefreshLook();
}

void VoiceBubble::RefreshLook()
{
    _duration_lb->setText(FormatDuration(_duration_ms));

    // 0..40s maps onto the width range; anything longer just stays at the cap
    const int span = VOICE_MAX_WIDTH - VOICE_MIN_WIDTH;
    const qreal ratio = qBound<qreal>(0.0, _duration_ms / 40000.0, 1.0);
    setFixedWidth(VOICE_MIN_WIDTH + int(span * ratio));
    _status_lb->setMinimumWidth(0);
    SetIcon(false, 0);
}

void VoiceBubble::SetIcon(bool playing, int step)
{
    if (_failed)
    {
        _icon->setPixmap(ElaIcon::getInstance()
                             ->getElaIcon(ElaIconType::VolumeXmark, VOICE_ICON_PX, _ink)
                             .pixmap(VOICE_ICON_PX, VOICE_ICON_PX));
        return;
    }
    // the speaker pulses between two volumes while the clip plays, so playback is visible
    // without an animated asset
    const ElaIconType::IconName glyph =
        playing && step % 2 == 1 ? ElaIconType::VolumeHigh : ElaIconType::VolumeLow;
    _icon->setPixmap(ElaIcon::getInstance()
                         ->getElaIcon(glyph, VOICE_ICON_PX, _ink)
                         .pixmap(VOICE_ICON_PX, VOICE_ICON_PX));
}

void VoiceBubble::setStatus(const QString& status)
{
    _idle_status = status;
    if (!_playing)
        _status_lb->setText(status);
}

QString VoiceBubble::statusText() const
{
    return _status_lb != nullptr ? _status_lb->text() : QString();
}

void VoiceBubble::setPath(const QString& path)
{
    _path = path;
}

void VoiceBubble::stopPlayback()
{
    if (_pulse != nullptr)
        _pulse->stop();
    if (_player != nullptr)
        _player->stop();
    _playing = false;
    SetIcon(false, 0);
    _status_lb->setText(_idle_status);
}

void VoiceBubble::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        emit sig_activated(this);
        onActivated();
    }
    BubbleFrame::mouseReleaseEvent(event);
}

void VoiceBubble::onActivated()
{
    if (_path.isEmpty() || _failed)
        return;
    if (_playing)
    {
        stopPlayback();
        return;
    }

    if (_player == nullptr)
    {
        _audio = new QAudioOutput(this);
        _player = new QMediaPlayer(this);
        _player->setAudioOutput(_audio);
        connect(_player, &QMediaPlayer::mediaStatusChanged, this,
                [this](QMediaPlayer::MediaStatus status) {
                    if (status != QMediaPlayer::EndOfMedia &&
                        status != QMediaPlayer::InvalidMedia)
                        return;
                    if (status == QMediaPlayer::InvalidMedia)
                    {
                        _failed = true;
                        _playing = false;
                        if (_pulse != nullptr)
                            _pulse->stop();
                        SetIcon(false, 0);
                        _status_lb->setText(QStringLiteral("无法播放"));
                        return;
                    }
                    stopPlayback();
                });
    }
    if (_pulse == nullptr)
    {
        _pulse = new QTimer(this);
        _pulse->setInterval(VOICE_PULSE_MS);
        connect(_pulse, &QTimer::timeout, this, [this]() {
            SetIcon(true, _pulse_step++);
        });
    }

    _player->setSource(QUrl::fromLocalFile(_path));
    _player->play();
    _playing = true;
    _pulse_step = 0;
    SetIcon(true, 0);
    _pulse->start();
    _status_lb->setText(QStringLiteral("播放中"));
}
