#include "mediarecorder.h"

#include <QAudioDevice>
#include <QAudioInput>
#include <QAudioOutput>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QMediaPlayer>
#include <QPushButton>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <QVBoxLayout>

#include "global.h"

namespace
{
QMediaFormat VoiceFormat(QString& ext)
{
    QMediaFormat format;
    format.setFileFormat(QMediaFormat::FileFormat::Ogg);
    format.setAudioCodec(QMediaFormat::AudioCodec::Opus);
    if (format.isSupported(QMediaFormat::ConversionMode::Encode))
    {
        ext = QStringLiteral("ogg");
        return format;
    }

    format = QMediaFormat();
    format.setFileFormat(QMediaFormat::FileFormat::Wave);
    format.setAudioCodec(QMediaFormat::AudioCodec::Wave);
    ext = QStringLiteral("wav");
    return format;
}
} // namespace

MediaCaptureDialog::MediaCaptureDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("录制语音"));
    setModal(true);
    setMinimumWidth(320);

    auto* layout = new QVBoxLayout(this);
    _time_lb = new QLabel(QStringLiteral("准备录制"), this);
    layout->addWidget(_time_lb);

    _error_lb = new QLabel(this);
    _error_lb->setStyleSheet(QStringLiteral("color: #d04040;"));
    _error_lb->hide();
    layout->addWidget(_error_lb);

    auto* buttons = new QHBoxLayout;
    _stop_btn = new QPushButton(QStringLiteral("停止并发送"), this);
    auto* cancel_btn = new QPushButton(QStringLiteral("取消"), this);
    buttons->addWidget(_stop_btn);
    buttons->addWidget(cancel_btn);
    layout->addLayout(buttons);

    connect(_stop_btn, &QPushButton::clicked, this, &MediaCaptureDialog::Stop);
    connect(cancel_btn, &QPushButton::clicked, this, &MediaCaptureDialog::Cancel);

    _auto_stop = new QTimer(this);
    _auto_stop->setSingleShot(true);
    connect(_auto_stop, &QTimer::timeout, this, &MediaCaptureDialog::Stop);

    // some backends accept stop() but never report StoppedState (no usable device behind the
    // port), which would leave the dialog on "正在保存…" forever
    _save_timeout = new QTimer(this);
    _save_timeout->setSingleShot(true);
    connect(_save_timeout, &QTimer::timeout, this, &MediaCaptureDialog::OnSaveTimeout);

    QTimer::singleShot(0, this, &MediaCaptureDialog::Start);
}

MediaCaptureDialog::~MediaCaptureDialog()
{
    if (_auto_stop != nullptr)
        _auto_stop->stop();
    if (_save_timeout != nullptr)
        _save_timeout->stop();
    // ~QMediaCaptureSession spins an event loop that re-emits recorder signals; by then the
    // child timers are already gone, so detach and tear the session down first
    if (_recorder != nullptr)
    {
        disconnect(_recorder, nullptr, this, nullptr);
        if (_recorder->recorderState() != QMediaRecorder::StoppedState)
            _recorder->stop();
    }
    delete _session;
    _session = nullptr;
    delete _recorder;
    _recorder = nullptr;
    CleanupTemp();
}

void MediaCaptureDialog::Start()
{
    if (QMediaDevices::defaultAudioInput().isNull())
    {
        _error_lb->setText(QStringLiteral("未检测到麦克风"));
        _error_lb->show();
        _stop_btn->setEnabled(false);
        return;
    }

    QString ext;
    const QMediaFormat format = VoiceFormat(ext);
    _path = QDir::temp().filePath(
        QStringLiteral("wechat_media_%1.%2")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces), ext));

    _session = new QMediaCaptureSession(this);
    _recorder = new QMediaRecorder(this);
    _session->setRecorder(_recorder);

    _audio = new QAudioInput(QMediaDevices::defaultAudioInput(), this);
    _session->setAudioInput(_audio);

    _recorder->setMediaFormat(format);
    _recorder->setQuality(QMediaRecorder::NormalQuality);
    _recorder->setOutputLocation(QUrl::fromLocalFile(_path));

    connect(_recorder, &QMediaRecorder::recorderStateChanged, this,
            &MediaCaptureDialog::OnRecorderState);
    connect(_recorder, &QMediaRecorder::errorOccurred, this, &MediaCaptureDialog::OnError);
    connect(_recorder, &QMediaRecorder::durationChanged, this, [this](qint64 duration) {
        if (_recorder->recorderState() == QMediaRecorder::RecordingState)
            _time_lb->setText(QStringLiteral("录制中 %1").arg(FormatDuration(int(duration))));
    });

    _recorder->record();
    _auto_stop->start(MEDIA_VOICE_MAX_MS);
}

void MediaCaptureDialog::Stop()
{
    if (_recorder == nullptr || _recorder->recorderState() == QMediaRecorder::StoppedState)
        return;
    _auto_stop->stop();
    _time_lb->setText(QStringLiteral("正在保存…"));
    _stop_btn->setEnabled(false);
    // finalising a short clip is quick; a backend that never reports StoppedState is broken
    _save_timeout->start(5000);
    _recorder->stop();
}

void MediaCaptureDialog::OnSaveTimeout()
{
    if (_recorder != nullptr && _recorder->recorderState() == QMediaRecorder::StoppedState)
        return;
    Fail(QStringLiteral("保存超时，录音设备无响应"));
}

// the caller shows the reason after the dialog closes, so it is kept and logged here
void MediaCaptureDialog::Fail(const QString& reason)
{
    _auto_stop->stop();
    _save_timeout->stop();
    _failed = true;
    _accepted = false;
    _error_message = reason;
    qWarning() << "media capture failed:" << reason;
    _error_lb->setText(reason);
    _error_lb->show();
    _stop_btn->setEnabled(false);
    CleanupTemp();
    reject();
}

void MediaCaptureDialog::Cancel()
{
    _accepted = false;
    _save_timeout->stop();
    _auto_stop->stop();
    if (_recorder != nullptr && _recorder->recorderState() != QMediaRecorder::StoppedState)
        _recorder->stop();
    reject();
}

void MediaCaptureDialog::OnRecorderState(QMediaRecorder::RecorderState state)
{
    if (state != QMediaRecorder::StoppedState || _path.isEmpty() || _failed)
        return;
    _save_timeout->stop();

    // the gstreamer backend appends its own extension (x.ogg -> x.ogg.ogv), so trust the recorder
    const QString actual = _recorder->actualLocation().toLocalFile();
    if (!actual.isEmpty() && actual != _path && QFile::exists(actual))
    {
        QFile::remove(_path);
        if (!QFile::rename(actual, _path))
            _path = actual;
    }
    const QFileInfo info(_path);
    _duration_ms = static_cast<int>(_recorder->duration());

    QString error;
    if (!info.exists())
        error = QStringLiteral("录音文件未生成: %1").arg(_path);
    else if (info.size() <= 0)
        error = QStringLiteral("录音文件为空: %1").arg(_path);
    else if (info.size() > MEDIA_VOICE_MAX_BYTES)
        error = QStringLiteral("语音文件超过大小限制");
    else if (_duration_ms <= 0 || _duration_ms > MEDIA_VOICE_MAX_MS)
        error = QStringLiteral("语音时长超出限制");

    if (!error.isEmpty())
    {
        Fail(error);
        return;
    }

    _accepted = true;
    accept();
}

void MediaCaptureDialog::OnError(QMediaRecorder::Error error, const QString& message)
{
    const QString reason = message.isEmpty() ? QStringLiteral("录制失败") : message;
    Fail(QStringLiteral("%1 (code %2)").arg(reason).arg(int(error)));
}

void MediaCaptureDialog::CleanupTemp()
{
    if (!_accepted && !_path.isEmpty())
        QFile::remove(_path);
}

int ProbeMediaDurationMs(const QString& path, int timeout_ms)
{
    QMediaPlayer player;
    QAudioOutput audio;
    player.setAudioOutput(&audio);

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    int duration_ms = -1;

    QObject::connect(&player, &QMediaPlayer::durationChanged, &loop, [&](qint64 duration) {
        if (duration > 0)
        {
            duration_ms = static_cast<int>(duration);
            loop.quit();
        }
    });
    QObject::connect(&player, &QMediaPlayer::errorOccurred, &loop,
                     [&](QMediaPlayer::Error, const QString&) { loop.quit(); });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);

    player.setSource(QUrl::fromLocalFile(path));
    player.play();
    timeout.start(timeout_ms);
    loop.exec();
    player.stop();
    return duration_ms;
}
