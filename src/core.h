#pragma once
#include <QtCore>
#include <optional>
#include <cmath>

struct Profile {
    static QString generateClientId();
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString name = "new connection", host, port = "1883", path = "ws", username, password;
    QString client = generateClientId(), ca, cert, key;
    QStringList filters{"#", "$SYS/#"};
    bool ws = false, tls = false, validate = true, demo = false, stored = false;
    QString uri() const;
    QJsonObject json() const;
    static Profile load(const QJsonObject &obj);
    std::optional<QString> problem() const;
};
#ifdef Q_OS_MACOS
inline constexpr bool canStoreSecrets = true;
bool saveSecret(const QString &id, const QString &password);
std::optional<QString> loadSecret(const QString &id);
#else
// Without a system password store, passwords last only until the application quits.
inline constexpr bool canStoreSecrets = false;
inline bool saveSecret(const QString &, const QString &password) {
    return password.isEmpty();
}
inline std::optional<QString> loadSecret(const QString &) {
    return {};
}
#endif

struct Message {
    QString topic;
    QByteArray payload;
    int qos = 0;
    bool retained = false;
    qint64 time = QDateTime::currentMSecsSinceEpoch();
    quint64 number = 0;
    qsizetype size() const { return ((payload.size() + 2) / 3) * 4; }
    qsizetype bufferCost() const { return 24 + size(); }
    QString text() const { return QString::fromUtf8(payload); }
};
// Drops the oldest entries until the new one fits both limits. An entry larger than the whole
// capacity is still kept, on its own, so the latest message is always available.
template <typename Item>
void appendHistory(QList<Item> &items, qsizetype &used, Item item, qsizetype limit, qsizetype capacity) {
    while (!items.isEmpty() && (items.size() >= limit || used + item.size() > capacity))
        used -= items.takeFirst().size();
    used += item.size();
    items.append(std::move(item));
}
struct History {
    QList<Message> messages;
    qsizetype bytes = 0;
    void append(const Message &m, int limit = 100, int budget = 20000);
};
inline constexpr auto pauseCapacity = 100000000;
inline constexpr auto maxPayload = 8 * 1024 * 1024;
QString durationText(qint64 milliseconds);
QString ageText(qint64 milliseconds);
// Shown instead of an age for a value the broker kept, since nobody knows when it was sent.
inline const QString storedText = "stored";
inline const QString storedHelp = "Kept by the broker. When it was sent is not known.";
QString readingText(double value);
QString abbreviatedNumber(double value);
QString brokerStatistic(const QByteArray &payload);
bool validFilter(const QString &filter);
bool matches(const QString &filter, const QString &topic);
bool validTopic(const QString &topic);
QString pretty(const QByteArray &input);

// One value inside a message. A plain message has a single leaf with an empty path.
struct Leaf {
    QString path, text;
    std::optional<double> number;
    // "ON", "false" and the like: a state that is graphed as a number but read as a word.
    bool word() const { return number && !text.isEmpty() && text.front().isLetter(); }
};
bool structured(const QByteArray &payload);
QList<Leaf> leaves(const QByteArray &payload);
// A whole message on one line, with JSON shown as "name: value" pairs.
QString oneLineText(const QByteArray &payload);
using Fields = QMap<QString, double>;
Fields numeric(const QByteArray &payload);

struct DiffLine {
    enum Kind { Same, Added, Removed } kind;
    QString text;
};
QList<DiffLine> difference(const QString &from, const QString &to);

// A command line: topic [--retain] [--confirm | --once] [--empty] message
// Options count only between the topic and the message, so a message is always sent as typed.
struct Command {
    QString topic, message;
    int qos = 0;
    bool retain = false, empty = false;
    bool hasTopic = false;   // a space follows the topic
    qsizetype wordStart = 0; // where the word being typed begins
    std::optional<QString> problem() const;
};
Command parseCommand(const QString &line);
QString quotedTopic(const QString &topic);
