#include "core.h"
#include <algorithm>
#include <array>
#include <vector>

QString Profile::generateClientId() {
    return "mqtt-dashboard-" + QUuid::createUuid().toString(QUuid::Id128).left(8);
}

QString Profile::uri() const {
    if (demo)
        return "offline://example";
    return (ws ? QString("ws") : QString("mqtt")) + (tls ? "s" : "") + "://" + host + ":" + port + "/" +
           (ws ? path : QString());
}
QJsonObject Profile::json() const {
    return {{"id", id},
            {"name", name},
            {"host", host},
            {"port", port},
            {"path", path},
            {"username", username},
            {"client", client},
            {"ca", ca},
            {"cert", cert},
            {"key", key},
            {"ws", ws},
            {"tls", tls},
            {"validate", validate},
            {"demo", demo},
            {"stored", stored},
            {"filters", QJsonArray::fromStringList(filters)}};
}
Profile Profile::load(const QJsonObject &o) {
    Profile p;
    if (!QUuid(o["id"].toString()).isNull())
        p.id = o["id"].toString();
    p.name = o["name"].toString();
    p.host = o["host"].toString();
    p.port = o["port"].toString("1883");
    p.path = o["path"].toString("ws");
    p.username = o["username"].toString();
    p.client = o["client"].toString(p.client);
    p.ca = o["ca"].toString();
    p.cert = o["cert"].toString();
    p.key = o["key"].toString();
    p.ws = o["ws"].toBool();
    p.tls = o["tls"].toBool();
    p.validate = o["validate"].toBool(true);
    p.demo = o["demo"].toBool();
    p.stored = o["stored"].toBool();
    p.filters.clear();
    for (const auto f : o["filters"].toArray())
        if (validFilter(f.toString()) && p.filters.size() < 256)
            p.filters.append(f.toString());
    return p;
}
std::optional<QString> Profile::problem() const {
    if (demo)
        return {};
    QUrl u;
    u.setHost(host);
    if (u.host().isEmpty() || !u.isValid() || host.size() > 255)
        return "Enter a valid host name or IP address.";
    if (!port.toUShort())
        return "Enter a port between 1 and 65535.";
    for (const auto &s : {client, username, password, path})
        if (s.contains(QChar::Null) || s.toUtf8().size() > 65535)
            return "A connection field is invalid or too long.";
    if (!password.isEmpty() && username.isEmpty())
        return "Enter a username for this password.";
    if (tls && (cert.isEmpty() != key.isEmpty()))
        return "Select both a client certificate and a client key.";
    for (const auto &f : filters)
        if (!validFilter(f))
            return "Check the subscription filters.";
    return {};
}
void History::append(const Message &m, int limit, int budget) {
    appendHistory(messages, bytes, m, limit, budget);
}

QString durationText(qint64 ms) {
    const double seconds = double(std::max<qint64>(0, ms)) / 1000;
    if (seconds < 10)
        return QString::number(seconds, 'f', 1) + " s";
    if (seconds < 60)
        return QString::number(std::floor(seconds)) + " s";
    if (seconds < 3600)
        return QString::number(std::floor(seconds / 60)) + " min";
    if (seconds < 48 * 3600)
        return QString::number(std::floor(seconds / 3600)) + " h";
    return QString::number(std::floor(seconds / 86400)) + " days";
}
QString ageText(qint64 ms) {
    if (ms < 2000)
        return "now";
    return ms < 10000 ? QString::number(ms / 1000) + " s" : durationText(ms);
}

QString readingText(double value) {
    if (value == 0)
        return "0";
    const auto magnitude = std::abs(value);
    const bool exponential = magnitude < 1e-6 || magnitude >= 1e21;
    return QString::number(value, exponential ? 'e' : 'f', QLocale::FloatingPointShortest)
        .replace("e-0", "e-");
}

QString abbreviatedNumber(double value) {
    constexpr std::array<double, 4> scales{1e3, 1e6, 1e9, 1e12};
    constexpr auto suffixes = "kMBT";
    // Three significant digits keep neighbouring axis labels distinct.
    const auto shorten = [](double v) { return QString::number(v, 'g', 3).toDouble(); };
    const double magnitude = std::abs(value);
    for (auto i = scales.size(); i > 0; --i) {
        if (magnitude < scales[i - 1])
            continue;
        double scaled = magnitude / scales[i - 1];
        scaled = scaled < 1000 ? shorten(scaled) : std::round(scaled);
        if (scaled >= 1000 && i < scales.size()) {
            ++i;
            scaled = 1;
        }
        return readingText(std::copysign(scaled, value)) + QLatin1Char(suffixes[i - 1]);
    }
    return readingText(value);
}

QString brokerStatistic(const QByteArray &payload) {
    // Accept a numeric prefix followed by units, such as "1234 bytes".
    static const QRegularExpression prefix(
        R"(\A[\s\x{feff}]*([+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?))",
        QRegularExpression::UseUnicodePropertiesOption);
    const auto text = QString::fromUtf8(payload.left(512 * 1024));
    const auto match = prefix.match(text);
    bool ok = false;
    const double number = match.capturedView(1).toDouble(&ok);
    return ok && std::isfinite(number) ? abbreviatedNumber(number) : text.left(64);
}

bool validTopic(const QString &s) {
    return !s.isEmpty() && !s.contains(QChar::Null) && !s.contains('+') && !s.contains('#') &&
           s.toUtf8().size() <= 65535;
}
bool validFilter(const QString &s) {
    if (s.isEmpty() || s.contains(QChar::Null) || s.toUtf8().size() > 65535)
        return false;
    const auto parts = s.split('/');
    for (qsizetype i = 0; i < parts.size(); ++i) {
        const auto &p = parts.at(i);
        if ((p.contains('+') && p != "+") || (p.contains('#') && (p != "#" || i + 1 != parts.size())))
            return false;
    }
    return true;
}
bool matches(const QString &filter, const QString &topic) {
    if (topic.startsWith('$') && !filter.startsWith('$'))
        return false;
    const auto levels = topic.split('/');
    qsizetype i = 0;
    for (const auto &f : filter.split('/')) {
        if (f == "#")
            return true;
        if (i >= levels.size() || (f != "+" && f != levels.at(i)))
            return false;
        ++i;
    }
    return levels.size() == i;
}
QString pretty(const QByteArray &input) {
    if (input.size() > 512 * 1024)
        return QString::fromUtf8(input.left(512 * 1024)) + "\n…";
    auto d = QJsonDocument::fromJson(input);
    if (d.isNull())
        return QString::fromUtf8(input);
    return QString::fromUtf8(d.toJson(QJsonDocument::Indented)).trimmed();
}
namespace {
std::optional<double> plottable(const QJsonValue &v) {
    if (v.isBool())
        return v.toBool() ? 1 : 0;
    if (v.isDouble())
        return v.toDouble();
    if (v.isString()) {
        QString s = v.toString();
        if (s.compare("on", Qt::CaseInsensitive) == 0)
            return 1;
        if (s.compare("off", Qt::CaseInsensitive) == 0)
            return 0;
        if (s.contains(',')) {
            static const QRegularExpression decimalComma(R"(\A[0-9]*,[0-9]+\z)");
            if (!decimalComma.match(s).hasMatch())
                return {};
            s.replace(',', '.');
        }
        bool ok = false;
        const double n = s.toDouble(&ok);
        if (ok && std::isfinite(n))
            return n;
    }
    return {};
}
struct LeafReader {
    QList<Leaf> result;
    int remaining = 4096;

    void read(const QJsonValue &v, const QString &path, int depth = 0) {
        if (remaining-- <= 0 || result.size() >= 512 || depth > 32)
            return;
        const auto prefix = path.isEmpty() ? QString() : path + ".";
        if (v.isObject()) {
            const auto object = v.toObject();
            for (auto it = object.constBegin(); it != object.constEnd() && remaining > 0; ++it)
                read(it.value(), prefix + it.key(), depth + 1);
        } else if (v.isArray()) {
            int i = 0;
            for (const auto item : v.toArray()) {
                if (remaining <= 0)
                    break;
                read(item, prefix + QString::number(i++), depth + 1);
            }
        } else {
            QString text = v.isDouble()   ? readingText(v.toDouble())
                           : v.isBool()   ? QString(v.toBool() ? "true" : "false")
                           : v.isString() ? v.toString()
                                          : QString("null");
            result.append({path, std::move(text), plottable(v)});
        }
    }
};
QJsonDocument document(const QByteArray &payload) {
    return payload.size() > 512 * 1024 ? QJsonDocument() : QJsonDocument::fromJson(payload);
}
} // namespace
bool structured(const QByteArray &payload) {
    return !document(payload).isNull();
}
QList<Leaf> leaves(const QByteArray &payload) {
    if (payload.isEmpty() || payload.size() > 512 * 1024)
        return {};
    const auto json = document(payload);
    LeafReader reader;
    if (json.isObject())
        reader.read(json.object(), {});
    else if (json.isArray())
        reader.read(json.array(), {});
    else
        reader.read(QString::fromUtf8(payload), {});
    return reader.result;
}
QString oneLineText(const QByteArray &payload) {
    const bool cut = payload.size() > 1600;
    // Names and values read more easily than JSON punctuation.
    if (!cut && structured(payload)) {
        QStringList parts;
        for (const auto &leaf : leaves(payload)) {
            const auto name = leaf.path.section('.', -1);
            parts.append(name.isEmpty() ? leaf.text : name + ": " + leaf.text);
        }
        if (!parts.isEmpty())
            return parts.join(", ").simplified();
    }
    auto text = QString::fromUtf8(payload.left(1600)).simplified();
    return cut ? text + "…" : text;
}
Fields numeric(const QByteArray &payload) {
    Fields fields;
    for (const auto &leaf : leaves(payload))
        if (leaf.number)
            fields.insert(leaf.path, *leaf.number);
    return fields;
}
QList<DiffLine> difference(const QString &from, const QString &to) {
    const auto a = from.split('\n'), b = to.split('\n');
    const auto n = a.size(), m = b.size();
    QList<DiffLine> result;
    // The table grows with both sides, so very long messages show only the current text.
    if (from == to || n > 512 || m > 512 || from.size() + to.size() > 131072) {
        for (const auto &line : b)
            result.append({DiffLine::Same, line});
        return result;
    }
    std::vector<std::vector<int>> common(n + 1, std::vector<int>(m + 1));
    for (auto i = n; i-- > 0;)
        for (auto j = m; j-- > 0;)
            common[i][j] =
                a.at(i) == b.at(j) ? 1 + common[i + 1][j + 1] : std::max(common[i + 1][j], common[i][j + 1]);
    qsizetype i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && a.at(i) == b.at(j)) {
            result.append({DiffLine::Same, b.at(j)});
            ++i;
            ++j;
        } else if (i < n && (j == m || common[i + 1][j] >= common[i][j + 1]))
            result.append({DiffLine::Removed, a.at(i++)});
        else
            result.append({DiffLine::Added, b.at(j++)});
    }
    return result;
}

Command parseCommand(const QString &line) {
    Command c;
    qsizetype i = 0;
    while (i < line.size() && line.at(i).isSpace())
        ++i;
    c.wordStart = i;
    if (i < line.size() && line.at(i) == '"') {
        const auto close = line.indexOf('"', i + 1);
        c.topic = line.mid(i + 1, close < 0 ? -1 : close - i - 1);
        i = close < 0 ? line.size() : close + 1;
    } else {
        const auto start = i;
        while (i < line.size() && !line.at(i).isSpace())
            ++i;
        c.topic = line.mid(start, i - start);
    }
    while (i < line.size() && line.at(i).isSpace()) {
        c.hasTopic = !c.topic.isEmpty();
        ++i;
        const auto end = line.indexOf(QRegularExpression("\\s"), i);
        const auto word = line.mid(i, end < 0 ? -1 : end - i);
        if (word == "--retain")
            c.retain = true;
        else if (word == "--confirm")
            c.qos = 1;
        else if (word == "--once")
            c.qos = 2;
        else if (word == "--empty")
            c.empty = true;
        else {
            c.wordStart = i;
            c.message = line.mid(i);
            return c;
        }
        i += word.size();
        c.wordStart = i;
    }
    return c;
}
std::optional<QString> Command::problem() const {
    if (topic.isEmpty())
        return "Type a topic, then a message.";
    if (!validTopic(topic))
        return "A topic can't contain + or #. Choose one exact topic.";
    if (empty && !message.isEmpty())
        return "Remove --empty or the message.";
    if (!empty && message.isEmpty())
        return "Now type the message to send.";
    if (message.toUtf8().size() > maxPayload)
        return "The message is larger than 8 MB.";
    return {};
}
QString quotedTopic(const QString &topic) {
    return topic.contains(' ') ? '"' + topic + '"' : topic;
}
