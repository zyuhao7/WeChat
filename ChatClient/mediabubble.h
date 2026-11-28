#ifndef MEDIABUBBLE_H
#define MEDIABUBBLE_H

#include <QString>
#include <QColor>

#include "bubbleframe.h"
#include "global.h"

class QLabel;
class QMediaPlayer;
class QAudioOutput;
class QTimer;

// Voice message, shaped like the WeChat bubble: a speaker glyph, the clip length, and a width
// that grows with the duration so a long clip is visibly longer than a short one.
class VoiceBubble : public BubbleFrame
{
    Q_OBJECT
public:
    VoiceBubble(ChatRole role, int duration_ms, QWidget* parent = nullptr);
    ~VoiceBubble() override;

    void setStatus(const QString& status);
    void setPath(const QString& path);
    void setDuration(int duration_ms);
    void stopPlayback();

    QString path() const
    {
        return _path;
    }
    QString statusText() const;

signals:
    void sig_activated(VoiceBubble* bubble);

protected:
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void onActivated();
    void RefreshLook();
    void SetIcon(bool playing, int step);

    QLabel* _icon = nullptr;
    QLabel* _duration_lb = nullptr;
    QLabel* _status_lb = nullptr;
    QMediaPlayer* _player = nullptr;
    QAudioOutput* _audio = nullptr;
    QTimer* _pulse = nullptr;
    QString _path;
    QString _idle_status; // the status shown while audio is not playing
    ChatRole _role;
    QColor _ink;
    int _duration_ms = 0;
    int _pulse_step = 0;
    bool _playing = false;
    bool _failed = false;
};

#endif // MEDIABUBBLE_H
