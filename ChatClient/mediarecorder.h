#ifndef MEDIARECORDER_H
#define MEDIARECORDER_H

#include <QDialog>
#include <QMediaRecorder>
#include <QString>

class QLabel;
class QPushButton;
class QMediaCaptureSession;
class QAudioInput;
class QTimer;

// Owns the capture session for one short voice clip and hands the finished temp file back to
// the chat page. It never sends anything itself.
class MediaCaptureDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MediaCaptureDialog(QWidget* parent = nullptr);
    ~MediaCaptureDialog() override;

    QString path() const
    {
        return _path;
    }
    int durationMs() const
    {
        return _duration_ms;
    }
    // True when capture or finalisation failed, so the caller can fall back to importing a file.
    bool recordingFailed() const
    {
        return _failed;
    }
    QString errorMessage() const
    {
        return _error_message;
    }

private slots:
    void Start();
    void Stop();
    void Cancel();
    void OnSaveTimeout();

private:
    void OnRecorderState(QMediaRecorder::RecorderState state);
    void OnError(QMediaRecorder::Error error, const QString& message);
    void CleanupTemp();
    void Fail(const QString& reason);

    QString _path;
    QString _error_message;
    int _duration_ms = 0;
    bool _accepted = false;
    bool _failed = false;

    QLabel* _time_lb = nullptr;
    QLabel* _error_lb = nullptr;
    QPushButton* _stop_btn = nullptr;
    QMediaCaptureSession* _session = nullptr;
    QAudioInput* _audio = nullptr;
    QMediaRecorder* _recorder = nullptr;
    QTimer* _auto_stop = nullptr;
    QTimer* _save_timeout = nullptr;
};

// Loads only the duration of an imported file; -1 means the format could not be decoded.
int ProbeMediaDurationMs(const QString& path, int timeout_ms = 3000);

#endif // MEDIARECORDER_H
