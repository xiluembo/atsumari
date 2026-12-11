#ifndef TIKFINITYCHATREADER_H
#define TIKFINITYCHATREADER_H

#include <QJsonObject>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <QWebSocket>

#include "emojimapper.h"

class TikFinityChatReader : public QObject
{
    Q_OBJECT

public:
    explicit TikFinityChatReader(QObject *parent = nullptr);
    void start();

signals:
    void connected();
    void giftReceived(const QString &sender, const QString &name, int count);
    void viewerJoined(const QString &sender);
    void viewerLeft(const QString &sender);
    void chatMessage(const QString &sender, const QString &text);
    void emojiSent(const QString &slug, const QString &emoji);
    void imageSent(const QString &id, const QString &url);

private:
    friend class TikFinityChatReaderTests;

    void receiveMessage(const QString &message);
    void receiveEvent(const QJsonObject &frame);
    void receiveEmote(const QJsonObject &entry);
    void receiveGift(const QJsonObject &data, const QString &sender);
    void sendImage(const QString &kind, const QString &id, const QString &url);
    void retry();

    QWebSocket m_socket;
    QTimer m_reconnect;
    EmojiMapper m_emojiMapper;
    QSet<QString> m_seen;
    QQueue<QString> m_seenOrder;
    int m_retryDelay = 1000;
};

#endif
