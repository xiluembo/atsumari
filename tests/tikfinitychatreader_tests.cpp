#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "../settings_defaults.h"
#include "../tikfinitychatreader.h"

class TikFinityChatReaderTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(m_settingsDir.isValid());
        QCoreApplication::setOrganizationName("AtsumariTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    }

    void chatImagesAndStickersWithoutText()
    {
        TikFinityChatReader reader;
        QSignalSpy images(&reader, &TikFinityChatReader::imageSent);
        QSignalSpy chat(&reader, &TikFinityChatReader::chatMessage);
        const QString frame = R"({"event":"chat","data":{"msgId":"10","comment":" ",
            "emotes":[{"emoteId":"11","emoteImageUrl":"https://cdn.example/emote.png"},
                       {"emote":{"emoteId":"12","image":{"urlList":["https://cdn.example/sticker.webp"]}}}]}})";
        reader.receiveMessage(frame);
        reader.receiveMessage(frame);

        QCOMPARE(chat.size(), 1);
        QCOMPARE(images.size(), 2);
        QCOMPARE(images.at(0).at(0).toString(), QString("tikfinity-emote-11"));
        QCOMPARE(images.at(1).at(1).toString(), QString("https://cdn.example/sticker.webp"));
    }

    void giftsWaitForComboEnd()
    {
        TikFinityChatReader reader;
        QSignalSpy images(&reader, &TikFinityChatReader::imageSent);
        reader.receiveMessage(R"({"event":"gift","data":{"msgId":"20","giftId":5655,"repeatEnd":false,
            "giftPictureUrl":"https://cdn.example/rose.png"}})");
        QCOMPARE(images.size(), 0);

        reader.receiveMessage(R"({"event":"gift","data":{"msgId":"20","giftId":5655,"repeatEnd":true,
            "gift":{"giftImage":{"url":["https://cdn.example/rose.png"]}}}})");
        QCOMPARE(images.size(), 1);
        QCOMPARE(images.at(0).at(0).toString(), QString("tikfinity-gift-5655"));
        QCOMPARE(images.at(0).at(1).toString(), QString("https://cdn.example/rose.png"));
    }

    void excludesAccountsAndIgnoresInvalidImageUrls()
    {
        QSettings().setValue(CFG_EXCLUDE_CHAT, QStringList{"viewer"});
        TikFinityChatReader reader;
        QSignalSpy images(&reader, &TikFinityChatReader::imageSent);
        reader.receiveMessage(R"([{"event":"emote","data":{"user":{"uniqueId":"Viewer"},
            "emoteList":[{"emoteImageUrl":"https://cdn.example/sticker.png"}]}},
            {"event":"gift","data":{"giftPictureUrl":"file:///tmp/gift.png"}}])");
        QCOMPARE(images.size(), 0);
    }

private:
    QTemporaryDir m_settingsDir;
};

QTEST_GUILESS_MAIN(TikFinityChatReaderTests)
#include "tikfinitychatreader_tests.moc"
