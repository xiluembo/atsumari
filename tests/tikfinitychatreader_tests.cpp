#include "tikfinitychatreader_tests.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

#include "../settings_defaults.h"
#include "../tikfinitychatreader.h"

void TikFinityChatReaderTests::initTestCase()
{
    QVERIFY(m_settingsDir.isValid());
    QCoreApplication::setOrganizationName("AtsumariTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
}

void TikFinityChatReaderTests::chatImagesAndStickersWithoutText()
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

void TikFinityChatReaderTests::giftsWaitForComboEnd()
{
    TikFinityChatReader reader;
    QSignalSpy images(&reader, &TikFinityChatReader::imageSent);
    QSignalSpy gifts(&reader, &TikFinityChatReader::giftReceived);
    reader.receiveMessage(R"({"event":"gift","data":{"msgId":"20","giftId":5655,"repeatEnd":false,
        "giftPictureUrl":"https://cdn.example/rose.png"}})");
    QCOMPARE(images.size(), 0);
    QCOMPARE(gifts.size(), 0);

    reader.receiveMessage(R"({"event":"gift","data":{"msgId":"20","giftId":5655,"repeatEnd":true,
        "uniqueId":"viewer","giftName":"Rose","repeatCount":3,
        "gift":{"giftImage":{"url":["https://cdn.example/rose.png"]}}}})");
    QCOMPARE(gifts.size(), 1);
    QCOMPARE(gifts.at(0), (QVariantList{QString("viewer"), QString("Rose"), 3}));
    QCOMPARE(images.size(), 1);
    QCOMPARE(images.at(0).at(0).toString(), QString("tikfinity-gift-5655"));
    QCOMPARE(images.at(0).at(1).toString(), QString("https://cdn.example/rose.png"));

    reader.receiveMessage(R"({"event":"gift","data":{"msgId":"21","giftName":"Rose"}})");
    QCOMPARE(gifts.size(), 2);
    QCOMPARE(images.size(), 1);
}

void TikFinityChatReaderTests::logsExplicitViewerPresence()
{
    QSettings().setValue(CFG_EXCLUDE_CHAT, QStringList{"excluded"});
    TikFinityChatReader reader;
    QSignalSpy joined(&reader, &TikFinityChatReader::viewerJoined);
    QSignalSpy left(&reader, &TikFinityChatReader::viewerLeft);
    QSignalSpy chat(&reader, &TikFinityChatReader::chatMessage);
    reader.receiveMessage(R"([{"event":"member","data":{"uniqueId":"viewer","msgId":"1"}},
        {"event":"join","data":{"uniqueId":"viewer","msgId":"1"}},
        {"event":"member","data":{"uniqueId":"Excluded"}},
        {"event":"roomUser","data":{"viewerCount":0}},
        {"event":"leave","data":{"user":{"uniqueId":"viewer"},"msgId":"2"}},
        {"event":"viewerLeave","data":{"uniqueId":"viewer","msgId":"2"}}])");

    QCOMPARE(joined.size(), 1);
    QCOMPARE(joined.at(0).at(0).toString(), QString("viewer"));
    QCOMPARE(left.size(), 1);
    QCOMPARE(left.at(0).at(0).toString(), QString("viewer"));
    QCOMPARE(chat.size(), 0);
}

void TikFinityChatReaderTests::excludesAccountsAndIgnoresInvalidImageUrls()
{
    QSettings().setValue(CFG_EXCLUDE_CHAT, QStringList{"viewer"});
    TikFinityChatReader reader;
    QSignalSpy images(&reader, &TikFinityChatReader::imageSent);
    reader.receiveMessage(R"([{"event":"emote","data":{"user":{"uniqueId":"Viewer"},
        "emoteList":[{"emoteImageUrl":"https://cdn.example/sticker.png"}]}},
        {"event":"gift","data":{"giftPictureUrl":"file:///tmp/gift.png"}}])");
    QCOMPARE(images.size(), 0);
}

QTEST_GUILESS_MAIN(TikFinityChatReaderTests)
