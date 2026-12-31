#include "tikfinitychatreader.h"

#include <QAbstractSocket>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QUrl>

#include <initializer_list>

#include "settings_defaults.h"

namespace {
QString idString(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    if (value.isDouble())
        return QString::number(value.toInteger());
    return {};
}

QString imageUrl(const QJsonValue &value)
{
    const auto usable = [](const QString &text) {
        const QUrl url(text);
        return url.isValid() && url.scheme() == "https" && !url.host().isEmpty()
            && url.userInfo().isEmpty() && url.port(-1) == -1;
    };
    if (usable(value.toString()))
        return value.toString();
    for (const auto &item : value.toArray()) {
        if (usable(item.toString()))
            return item.toString();
    }
    return {};
}

QString firstImage(std::initializer_list<QJsonValue> values)
{
    for (const auto &value : values) {
        const QString url = imageUrl(value);
        if (!url.isEmpty())
            return url;
    }
    return {};
}
}

TikFinityChatReader::TikFinityChatReader(QObject *parent)
    : QObject(parent)
{
    m_reconnect.setSingleShot(true);
    connect(&m_reconnect, &QTimer::timeout, this, &TikFinityChatReader::start);
    connect(&m_socket, &QWebSocket::connected, this, [this] {
        m_reconnect.stop();
        m_retryDelay = 1000;
        emit connected();
    });
    connect(&m_socket, &QWebSocket::textMessageReceived, this, &TikFinityChatReader::receiveMessage);
    connect(&m_socket, &QWebSocket::disconnected, this, &TikFinityChatReader::retry);
    connect(&m_socket, &QWebSocket::errorOccurred, this, &TikFinityChatReader::retry);
}

void TikFinityChatReader::start()
{
    if (m_socket.state() == QAbstractSocket::UnconnectedState)
        m_socket.open(QUrl(QStringLiteral("ws://127.0.0.1:21213/")));
}

void TikFinityChatReader::retry()
{
    if (!m_reconnect.isActive()) {
        m_reconnect.start(m_retryDelay);
        m_retryDelay = qMin(m_retryDelay * 2, 30000);
    }
}

void TikFinityChatReader::receiveMessage(const QString &message)
{
    const auto document = QJsonDocument::fromJson(message.toUtf8());
    if (document.isObject())
        receiveEvent(document.object());
    else if (document.isArray()) {
        for (const auto &frame : document.array())
            receiveEvent(frame.toObject());
    }
}

void TikFinityChatReader::receiveEvent(const QJsonObject &frame)
{
    QString event = frame.value("event").toString();
    if (event == "member" || event == "viewerJoin")
        event = QStringLiteral("join");
    else if (event == "viewerLeave")
        event = QStringLiteral("leave");

    const bool presence = event == "join" || event == "leave";
    if (!presence && event != "chat" && event != "emote" && event != "sticker" && event != "gift")
        return;

    const QJsonObject data = frame.value("data").toObject();
    QString sender = data.value("uniqueId").toString();
    if (sender.isEmpty())
        sender = data.value("user").toObject().value("uniqueId").toString();

    const auto excluded = QSettings().value(CFG_EXCLUDE_CHAT, DEFAULT_EXCLUDE_CHAT).toStringList();
    if (excluded.contains(sender, Qt::CaseInsensitive))
        return;

    // A combo can update repeatedly before its final gift event.
    if (event == "gift") {
        const auto end = data.value("repeatEnd");
        if ((end.isBool() && !end.toBool()) || (end.isDouble() && end.toInt() == 0))
            return;
    }

    QString id = idString(data.value("msgId"));
    if (id.isEmpty())
        id = idString(data.value("eventId"));
    if (!id.isEmpty()) {
        const QString key = event + ':' + id;
        if (m_seen.contains(key))
            return;
        m_seen.insert(key);
        m_seenOrder.enqueue(key);
        if (m_seenOrder.size() > 512)
            m_seen.remove(m_seenOrder.dequeue());
    }

    if (presence) {
        if (sender.isEmpty())
            return;
        if (event == "join")
            emit viewerJoined(sender);
        else
            emit viewerLeft(sender);
        return;
    }

    if (event == "gift") {
        receiveGift(data, sender);
        return;
    }

    for (const auto &entry : data.value("emotes").toArray())
        receiveEmote(entry.toObject());
    if (event != "chat") {
        for (const auto &entry : data.value("emoteList").toArray())
            receiveEmote(entry.toObject());
        receiveEmote(data);
        return;
    }

    const QString comment = data.value("comment").toString();
    emit chatMessage(sender, comment);
    QString remaining = comment;
    QSet<QString> emitted;
    while (!remaining.isEmpty()) {
        const auto match = m_emojiMapper.findBestMatch(remaining);
        if (match.first.isEmpty()) {
            remaining.remove(0, 1);
            continue;
        }
        if (!emitted.contains(match.second)) {
            emitted.insert(match.second);
            emit emojiSent(match.second, match.first);
        }
        remaining.remove(0, match.first.size());
    }
}

void TikFinityChatReader::receiveEmote(const QJsonObject &entry)
{
    auto emote = entry.value("emote").toObject();
    if (emote.isEmpty())
        emote = entry.value("sticker").toObject();
    if (emote.isEmpty())
        emote = entry;
    const auto image = emote.value("image").toObject();
    QString id = idString(emote.value("emoteId"));
    if (id.isEmpty())
        id = idString(emote.value("stickerId"));
    sendImage("emote", id,
              firstImage({emote.value("emoteImageUrl"), emote.value("imageUrl"),
                          emote.value("stickerImageUrl"), image.value("urlList"), image.value("url")}));
}

void TikFinityChatReader::receiveGift(const QJsonObject &data, const QString &sender)
{
    auto gift = data.value("gift").toObject();
    if (gift.isEmpty())
        gift = data.value("giftDetails").toObject();
    const auto extended = data.value("extendedGiftInfo").toObject();
    QString id = idString(data.value("giftId"));
    if (id.isEmpty())
        id = idString(gift.value("id"));
    QString name = data.value("giftName").toString();
    if (name.isEmpty())
        name = gift.value("name").toString(gift.value("giftName").toString());
    if (name.isEmpty())
        name = extended.value("name").toString();
    if (name.isEmpty())
        name = id.isEmpty() ? tr("Gift") : tr("Gift #%1").arg(id);
    emit giftReceived(sender, name, qMax(1, data.value("repeatCount").toInt(1)));

    sendImage("gift", id, firstImage({data.value("giftPictureUrl"), gift.value("giftPictureUrl"),
                                      gift.value("imageUrl"), gift.value("pictureUrl"),
                                      gift.value("giftImage").toObject().value("url"),
                                      gift.value("image").toObject().value("url"),
                                      extended.value("pictureUrl"),
                                      extended.value("image").toObject().value("url")}));
}

void TikFinityChatReader::sendImage(const QString &kind, const QString &id, const QString &url)
{
    if (url.isEmpty())
        return;
    const QString key = id.isEmpty()
        ? QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex())
        : id;
    emit imageSent(QStringLiteral("tikfinity-%1-%2").arg(kind, key), url);
}
