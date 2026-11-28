#ifndef FILETRANSFERMGR_H
#define FILETRANSFERMGR_H

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <memory>
#include <vector>

#include "global.h"
#include "singleton.h"

// The server relays every chunk and stores nothing, so a whole transfer lives in these two
// maps. The sender slices its file and keeps a bounded window of chunks in flight; the
// receiver writes each chunk at its own offset and only renames the file once every index
// has arrived. An automatic reconnect keeps both sides in place and resumes from the lowest
// unacknowledged chunk; only a final close tears them down.
struct OutgoingFile
{
    QString file_id;
    QString kind; // "" / "voice"
    int to_uid = 0;
    QString name;
    qint64 size = 0;
    int total = 0;
    int next_index = 0; // the next chunk still to hand to the socket
    int acked = 0;
    int resume_from = 0;           // lowest index never acknowledged
    std::vector<char> acked_flags; // per-index confirmation, so a hole is never skipped
    QFile file;
    QSet<int> in_flight;
    qint64 last_ack = 0;
    qint64 peer_offline_since = 0; // first "peer offline" reply since the last success
    qint64 peer_retry_at = 0;

    // A receiver ignores duplicates, so an acknowledgement is only monotonic when it is
    // counted per index: a hole left by a lost frame must stay the resume point.
    void MarkAcked(int index)
    {
        if (index < 0 || index >= total || acked_flags[static_cast<size_t>(index)])
            return;
        acked_flags[static_cast<size_t>(index)] = 1;
        ++acked;
        while (resume_from < total && acked_flags[static_cast<size_t>(resume_from)])
            ++resume_from;
    }
};

struct IncomingFile
{
    QString file_id;
    QString kind; // "" / "voice"
    int from_uid = 0;
    int to_uid = 0;
    QString name;
    QString path; // final location, chosen on the first chunk
    qint64 size = 0;
    int total = 0;
    int received = 0;
    QFile file;
    QSet<int> arrived;
    qint64 last_chunk = 0;
};

class FileTransferMgr : public QObject, public Singleton<FileTransferMgr>
{
    Q_OBJECT
public:
    friend class Singleton<FileTransferMgr>;
    ~FileTransferMgr();

    // Returns the id the transfer is tracked under, or an empty string when the file was
    // rejected before a byte went out; the reason is then left in error when it is non-null.
    QString SendFile(int to_uid, const QString& path, QString* error = nullptr);
    // Media keeps the message id as the transfer id, so history and the chunk stream agree.
    QString SendMedia(int to_uid, const QString& path, const QString& file_id, const QString& kind,
                      QString* error = nullptr);

    static QString SanitizeFileName(const QString& name);
    static int ChunkCount(qint64 size);
    static qint64 ChunkLength(qint64 size, int index);
    static QString DefaultSaveDir();
    // Media is stored under <AppData>/media/<direction>/<msgid>.<ext>, never under a remote name.
    static QString MediaCachePath(bool outgoing, const QString& file_id, const QString& name,
                                  const QString& kind);
    static bool IsValidMediaId(const QString& id);
    // A chunk the server could not hand to a live receiver: keep it and retry.
    static bool IsPeerUnavailableError(int error);

public slots:
    void slot_file_rsp(int error, const QString& file_id, int index);
    void slot_file_chunk(const QJsonObject& obj);
    void slot_check_timeouts();
    void slot_connection_closed();
    void slot_reconnected();
    void slot_reconnect_failed();

signals:
    void sig_send_progress(QString file_id, int percent);
    void sig_send_finished(QString file_id);
    void sig_send_failed(QString file_id, QString reason);
    void sig_recv_started(QString file_id, int from_uid, QString name, qint64 size, QString kind);
    void sig_recv_progress(QString file_id, int percent);
    void sig_recv_finished(QString file_id, int from_uid, QString name, QString path, QString kind);
    void sig_recv_failed(QString file_id, QString reason);

private:
    FileTransferMgr();
    QString StartSend(int to_uid, const QString& path, const QString& file_id, const QString& kind,
                      QString* error);
    void Pump(OutgoingFile& out);
    void PauseAll();
    void ResumeAll();
    void FailAll(const QString& reason);
    void FailSend(const QString& file_id, const QString& reason);
    void FailRecv(const QString& file_id, const QString& reason);
    std::shared_ptr<IncomingFile> OpenIncoming(const QString& file_id, int from_uid, int to_uid,
                                               const QString& name, qint64 size, int total,
                                               const QString& kind);
    void FinishRecv(const QString& file_id);
    static QString UniquePath(const QString& dir, const QString& name);

    QHash<QString, std::shared_ptr<OutgoingFile>> _sending;
    QHash<QString, std::shared_ptr<IncomingFile>> _receiving;
    QTimer _watchdog;
    bool _suspended = false;
};

#endif // FILETRANSFERMGR_H
