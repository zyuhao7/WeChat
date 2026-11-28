#include <QtTest>

#include <QDir>
#include <QJsonObject>
#include <QLabel>
#include <QSignalSpy>
#include <QTemporaryFile>
#include <QUuid>
#include <memory>

#include "chatuserwid.h"
#include "filetransfermgr.h"
#include "global.h"
#include "userdata.h"

namespace
{
QJsonObject MakeMeta(const QString& file_id, const QString& name, double size, int duration_ms)
{
    QJsonObject meta;
    meta["fileid"] = file_id;
    meta["name"] = name;
    meta["size"] = size;
    meta["duration_ms"] = duration_ms;
    return meta;
}

QJsonObject MakeItem(const QString& msg_id, const QString& content, const QString& type,
                     const QJsonObject& meta = QJsonObject())
{
    QJsonObject item;
    item["msgid"] = msg_id;
    item["content"] = content;
    item["type"] = type;
    if (!meta.isEmpty())
        item["meta"] = meta;
    return item;
}

QString SidebarText(const std::shared_ptr<TextChatData>& msg)
{
    auto info = std::make_shared<UserInfo>(1, "peer", "");
    ChatUserWid wid;
    wid.SetInfo(info);
    wid.UpdateLastMsg({msg});
    auto* label = wid.findChild<QLabel*>("user_chat_lb");
    return label != nullptr ? label->text() : QString();
}
} // namespace

class MediaMessageTest : public QObject
{
    Q_OBJECT

private slots:
    void textItemDefaultsToText()
    {
        std::shared_ptr<TextChatData> parsed;
        QVERIFY(ParseTextChatItem(MakeItem("m1", "hello", ""), 1, 2, parsed));
        QCOMPARE(parsed->_msg_type, QStringLiteral("text"));
        QCOMPARE(parsed->_msg_content, QStringLiteral("hello"));
    }

    void voiceMetaIsParsed()
    {
        std::shared_ptr<TextChatData> parsed;
        const auto item =
            MakeItem("m2", "voice.ogg", "voice", MakeMeta("m2", "voice.ogg", 48213.0, 7300));
        QVERIFY(ParseTextChatItem(item, 1, 2, parsed));
        QCOMPARE(parsed->_msg_type, QStringLiteral("voice"));
        QCOMPARE(parsed->_duration_ms, 7300);
        QCOMPARE(parsed->_file_size, qint64(48213));
    }

    void mediaRejectsMismatchedOrMissingMeta()
    {
        std::shared_ptr<TextChatData> parsed;
        QVERIFY(!ParseTextChatItem(MakeItem("m4", "voice.ogg", "voice"), 1, 2, parsed));
        QVERIFY(!ParseTextChatItem(
            MakeItem("m4", "voice.ogg", "voice", MakeMeta("other", "voice.ogg", 10, 1000)), 1, 2,
            parsed));

        auto meta = MakeMeta("m5", "voice.ogg", 10, 1000);
        meta.remove("duration_ms");
        QVERIFY(!ParseTextChatItem(MakeItem("m5", "voice.ogg", "voice", meta), 1, 2, parsed));
    }

    void mediaRejectsBadNamesAndLimits()
    {
        std::shared_ptr<TextChatData> parsed;
        QVERIFY(!ParseTextChatItem(
            MakeItem("m6", "x.ogg", "voice", MakeMeta("m6", "../x.ogg", 10, 1000)), 1, 2, parsed));
        QVERIFY(!ParseTextChatItem(
            MakeItem("m7", "x.ogg", "voice",
                     MakeMeta("m7", "x.ogg", 10, MEDIA_VOICE_MAX_MS + 1)),
            1, 2, parsed));
        QVERIFY(!ParseTextChatItem(
            MakeItem("m8", "x.ogg", "voice",
                     MakeMeta("m8", "x.ogg", MEDIA_VOICE_MAX_BYTES + 1, 1000)),
            1, 2, parsed));
    }

    void unknownTypeIsRejected()
    {
        std::shared_ptr<TextChatData> parsed;
        QVERIFY(!ParseTextChatItem(MakeItem("m10", "x", "sticker"), 1, 2, parsed));
    }

    void durationFormatting()
    {
        QCOMPARE(FormatDuration(0), QStringLiteral("0:00"));
        QCOMPARE(FormatDuration(7000), QStringLiteral("0:07"));
        QCOMPARE(FormatDuration(65000), QStringLiteral("1:05"));
        QCOMPARE(FormatDuration(-5), QStringLiteral("0:00"));
    }

    void mediaCachePathUsesIdAndWhitelistedExtension()
    {
        const QString path =
            FileTransferMgr::MediaCachePath(true, "abc-123", "voice.ogg", "voice");
        QVERIFY(path.endsWith(QStringLiteral("/media/outgoing/abc-123.ogg")));

        // the remote name never becomes part of the path
        const QString evil =
            FileTransferMgr::MediaCachePath(false, "abc-123", "../../evil.ogg", "voice");
        QVERIFY(evil.endsWith(QStringLiteral("/media/incoming/abc-123.ogg")));
        QVERIFY(!evil.contains(QStringLiteral("evil")));

        QVERIFY(FileTransferMgr::MediaCachePath(true, "abc-123", "x.exe", "voice").isEmpty());
        QVERIFY(FileTransferMgr::MediaCachePath(true, "bad/id", "x.ogg", "voice").isEmpty());
        QVERIFY(FileTransferMgr::MediaCachePath(true, "abc-123", "x.ogg", "file").isEmpty());
    }

    void sendMediaRejectsInvalidIdBeforeReading()
    {
        QString error;
        QVERIFY(FileTransferMgr::GetInstance()
                    ->SendMedia(5, "/nonexistent/media.ogg", "bad/id", "voice", &error)
                    .isEmpty());
        QCOMPARE(error, QStringLiteral("消息 ID 无效"));
    }

    void sendMediaKeepsCallerFileId()
    {
        QTemporaryFile file(QDir::tempPath() + QStringLiteral("/day39-XXXXXX.ogg"));
        QVERIFY(file.open());
        QCOMPARE(file.write("RIFFtest"), qint64(8));
        file.close();

        QString error;
        const QString id = FileTransferMgr::GetInstance()->SendMedia(
            5, file.fileName(), QStringLiteral("caller-msg-id"), QStringLiteral("voice"), &error);
        QCOMPARE(id, QStringLiteral("caller-msg-id"));
        QVERIFY(error.isEmpty());
    }

    void mismatchedChunkKindFailsTransfer()
    {
        auto mgr = FileTransferMgr::GetInstance();
        QSignalSpy failed(mgr.get(), &FileTransferMgr::sig_recv_failed);
        const QString file_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const qint64 size = FILE_CHUNK_BYTES + 1;

        const auto chunk = [&](int index, const QString& kind) {
            const int len = static_cast<int>(FileTransferMgr::ChunkLength(size, index));
            QJsonObject obj;
            obj["fileid"] = file_id;
            obj["filename"] = QStringLiteral("voice.ogg");
            obj["fromuid"] = 1;
            obj["touid"] = 2;
            obj["filesize"] = size;
            obj["index"] = index;
            obj["total"] = 2;
            obj["kind"] = kind;
            obj["data"] = QString::fromLatin1(QByteArray(len, 'a').toBase64());
            return obj;
        };

        mgr->slot_file_chunk(chunk(0, QStringLiteral("voice")));
        // an empty kind is a plain file chunk; it must not be mixed into a media transfer
        mgr->slot_file_chunk(chunk(1, QString()));

        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().at(0).toString(), file_id);
        QCOMPARE(failed.first().at(1).toString(), QStringLiteral("文件信息不一致"));
    }

    void sidebarPreviewsMediaAndFiles()
    {
        auto voice = std::make_shared<TextChatData>("id1", "voice.ogg", 1, 2, "voice");
        voice->_duration_ms = 7000;
        QCOMPARE(SidebarText(voice), QStringLiteral("[语音] 0:07"));

        auto file = std::make_shared<TextChatData>("id3", "report.pdf", 1, 2, "file");
        QCOMPARE(SidebarText(file), QStringLiteral("[文件] report.pdf"));
    }
};

QObject* createMediaMessageTest()
{
    return new MediaMessageTest;
}

#include "test_media.moc"
