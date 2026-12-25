#include "mqtt.h"
namespace {
constexpr quint16 keepaliveSeconds = 60;
int octet(const QByteArray &bytes, qsizetype i) {
    return static_cast<unsigned char>(bytes.at(i));
}
quint16 word(const QByteArray &bytes, qsizetype i) {
    return (octet(bytes, i) << 8) | octet(bytes, i + 1);
}
QByteArray pairBytes(quint16 n) {
    return QByteArray(1, char(n >> 8)) + char(n & 255);
}
QByteArray part(const QString &s) {
    const auto bytes = s.toUtf8();
    return pairBytes(quint16(bytes.size())) + bytes;
}
QByteArray randomBytes(int n) {
    QByteArray bytes(n, Qt::Uninitialized);
    for (auto &c : bytes)
        c = char(QRandomGenerator::system()->generate() & 255);
    return bytes;
}
QByteArray frame(QByteArray data, int opcode = 2) {
    QByteArray result(1, char(0x80 | opcode));
    const auto n = data.size();
    if (n < 126)
        result += char(128 + n);
    else if (n <= 65535) {
        result += char(254);
        result += pairBytes(quint16(n));
    } else {
        result += char(255);
        for (int shift = 56; shift >= 0; shift -= 8)
            result += char((quint64(n) >> shift) & 255);
    }
    const auto mask = randomBytes(4);
    for (qsizetype i = 0; i < n; ++i)
        data[i] = char(data.at(i) ^ mask.at(i % 4));
    return result + mask + data;
}
std::optional<QByteArray> certificate(const QString &path) {
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly) || file.size() < 128 ||
        file.size() > 16384)
        return {};
    return file.read(16384);
}
std::optional<QString> configureTls(QSslSocket &socket, const Profile &profile) {
    if (!QSslSocket::supportsSsl())
        return "TLS is unavailable.";
    auto config = QSslConfiguration::defaultConfiguration();
    config.setPeerVerifyMode(profile.validate ? QSslSocket::VerifyPeer : QSslSocket::VerifyNone);
    if (!profile.ca.isEmpty()) {
        const auto certs = QSslCertificate::fromData(certificate(profile.ca).value_or(QByteArray()));
        if (certs.isEmpty())
            return "Cannot read the server CA certificate.";
        config.setCaCertificates(certs);
    }
    if (!profile.cert.isEmpty()) {
        auto chain = QSslCertificate::fromData(certificate(profile.cert).value_or(QByteArray()));
        auto bytes = certificate(profile.key).value_or(QByteArray());
        QSslKey key(bytes, QSsl::Rsa);
        if (key.isNull())
            key = QSslKey(bytes, QSsl::Ec);
        if (chain.isEmpty() || key.isNull())
            return "Check the client certificate and PEM key.";
        config.setLocalCertificateChain(chain);
        config.setPrivateKey(key);
    }
    socket.setSslConfiguration(config);
    return {};
}
constexpr qsizetype maxPacket = maxPayload + 65545;
} // namespace
Client::Client(QObject *parent)
    : QObject(parent), socket(new QSslSocket(this)), timeout(new QTimer(this)), retry(new QTimer(this)),
      keepalive(new QTimer(this)), simulation(new QTimer(this)) {
    timeout->setSingleShot(true);
    retry->setSingleShot(true);
    keepalive->setInterval(keepaliveSeconds * 1000);
    keepalive->setTimerType(Qt::PreciseTimer);
    socket->setReadBufferSize(maxPacket + 65536);
    QPointer<Client> p(this);
    connect(timeout, &QTimer::timeout, this, [p] {
        if (p)
            p->down("Connection timed out.");
    });
    connect(retry, &QTimer::timeout, this, &Client::open);
    connect(simulation, &QTimer::timeout, this, &Client::simulate);
    connect(keepalive, &QTimer::timeout, this, [p] {
        if (!p || !p->online())
            return;
        if (p->pinging) {
            p->down("No response from broker.");
            return;
        }
        p->pinging = true;
        p->send(0xc0, {});
    });
    connect(socket, &QSslSocket::connected, this, [p] {
        if (p && !p->profile.tls)
            p->connected();
    });
    connect(socket, &QSslSocket::encrypted, this, &Client::connected);
    connect(socket, &QSslSocket::readyRead, this, &Client::read);
    connect(socket, &QSslSocket::errorOccurred, this, [p](QAbstractSocket::SocketError) {
        if (p)
            p->down(p->socket->errorString());
    });
    connect(socket, &QSslSocket::disconnected, this, [p] {
        if (p)
            p->down("Connection closed.");
    });
}
bool Client::online() const {
    return state == State::Live;
}
void Client::start(Profile options) {
    stop();
    profile = std::move(options);
    open();
}
void Client::stop() {
    reconnect = false;
    timeout->stop();
    retry->stop();
    keepalive->stop();
    simulation->stop();
    if (online() && !profile.demo) {
        socket->write(profile.ws ? frame(QByteArray::fromHex("e000")) : QByteArray::fromHex("e000"));
        socket->flush();
    }
    state = State::Idle;
    socket->abort();
    pending.clear();
    incoming.clear();
    wire.clear();
    packets.clear();
    profile.password.clear();
}
void Client::down(const QString &reason) {
    if (state == State::Idle || state == State::Waiting)
        return;
    state = reconnect ? State::Waiting : State::Idle;
    timeout->stop();
    keepalive->stop();
    socket->abort();
    if (reconnect)
        retry->start(1000);
    if (!pending.isEmpty())
        emit notice("Connection lost with unconfirmed packets.");
    emit failed(reason, reconnect);
}
void Client::open() {
    state = State::Opening;
    pending.clear();
    incoming.clear();
    buffered = 0;
    wire.clear();
    packets.clear();
    fragment = false;
    pinging = false;
    if (auto error = profile.problem()) {
        down(*error);
        return;
    }
    if (profile.demo) {
        tick = 0;
        state = State::Live;
        emit ready();
        for (int i = 0; i < 16; ++i)
            simulate();
        simulation->start(1500);
        return;
    }
    timeout->start(30000);
    if (profile.tls) {
        if (auto error = configureTls(*socket, profile)) {
            down(*error);
            return;
        }
        socket->connectToHostEncrypted(profile.host, profile.port.toUShort());
    } else
        socket->connectToHost(profile.host, profile.port.toUShort());
}
void Client::connected() {
    if (state != State::Opening)
        return;
    if (!profile.ws) {
        login();
        return;
    }
    state = State::Upgrade;
    const auto nonce = randomBytes(16).toBase64();
    accept =
        QCryptographicHash::hash(nonce + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1)
            .toBase64();
    auto path = profile.path;
    if (!path.startsWith('/'))
        path.prepend('/');
    QUrl address;
    address.setHost(profile.host);
    address.setPort(profile.port.toInt());
    const QByteArray request =
        "GET " + QUrl::toPercentEncoding(path, "/=&?%") +
        " HTTP/1.1\r\nHost: " + address.authority(QUrl::FullyEncoded).toUtf8() +
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + nonce +
        "\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: mqtt\r\n\r\n";
    write(request);
}
void Client::login() {
    state = State::Login;
    int flags = 2;
    if (!profile.username.isEmpty())
        flags |= 128;
    if (!profile.password.isEmpty())
        flags |= 64;
    auto body = part("MQTT") + char(4) + char(flags) + pairBytes(keepaliveSeconds) + part(profile.client);
    if (flags & 128)
        body += part(profile.username);
    if (flags & 64)
        body += part(profile.password);
    send(0x10, body);
}
bool Client::write(const QByteArray &bytes) {
    if (socket->bytesToWrite() > 2 * maxPacket || socket->write(bytes) != bytes.size()) {
        down("Could not queue data for the broker.");
        return false;
    }
    return true;
}
bool Client::send(int header, const QByteArray &body) {
    if (online())
        keepalive->start();
    QByteArray data(1, char(header));
    auto n = body.size();
    do {
        int b = n % 128;
        n /= 128;
        if (n)
            b |= 128;
        data += char(b);
    } while (n);
    data += body;
    return write(profile.ws ? frame(data) : data);
}
quint16 Client::identifier() {
    do {
        ++serial;
    } while (!serial || pending.contains(serial));
    return serial;
}
bool Client::publish(const QString &topic, const QByteArray &payload, int qos, bool retain) {
    if (!online() || !validTopic(topic) || payload.size() > maxPayload || qos < 0 || qos > 2 ||
        pending.size() >= 1024)
        return false;
    if (profile.demo) {
        for (const auto &f : profile.filters)
            if (matches(f, topic)) {
                emit received({topic, payload, qos, retain});
                break;
            }
        return true;
    }
    auto body = part(topic);
    if (qos) {
        const auto id = identifier();
        body += pairBytes(id);
        pending.insert(id, qos == 1 ? 4 : 5);
    }
    return send(0x30 | (qos << 1) | int(retain), body + payload);
}
bool Client::upgrade() {
    const auto end = wire.indexOf("\r\n\r\n");
    if (end < 0 || end > 16384) {
        if (wire.size() > 16384)
            down("WebSocket headers too large.");
        return false;
    }
    auto lines = wire.left(end).split('\n');
    wire.remove(0, end + 4);
    QMap<QByteArray, QByteArray> fields;
    const auto status = lines.takeFirst().simplified().split(' ');
    for (const auto &line : lines) {
        auto colon = line.indexOf(':');
        if (colon > 0)
            fields[line.left(colon).trimmed().toLower()] = line.mid(colon + 1).trimmed();
    }
    if (status.value(1) != "101" || fields.value("sec-websocket-accept") != accept ||
        fields.value("sec-websocket-protocol") != "mqtt" ||
        fields.value("upgrade").toLower() != "websocket" ||
        !fields.value("connection").toLower().contains("upgrade")) {
        down("WebSocket upgrade refused. Check the port and base path.");
        return false;
    }
    login();
    return state == State::Login;
}
bool Client::readFrame() {
    if (wire.size() < 2)
        return false;
    const int first = octet(wire, 0), op = first & 15;
    const bool final = (first & 128) != 0;
    quint64 size = octet(wire, 1);
    if ((first & 112) || size >= 128 || (op >= 8 && (!final || size > 125))) {
        down("Invalid WebSocket frame.");
        return false;
    }
    int offset = 2;
    if (size >= 126) {
        offset = size == 126 ? 4 : 10;
        if (wire.size() < offset)
            return false;
        size = 0;
        for (int i = 2; i < offset; ++i)
            size = size * 256 + octet(wire, i);
    }
    if (size > quint64(maxPacket)) {
        down("WebSocket frame too large.");
        return false;
    }
    if (wire.size() < offset + qsizetype(size))
        return false;
    auto data = wire.mid(offset, qsizetype(size));
    wire.remove(0, offset + qsizetype(size));
    if (op == 8) {
        down("WebSocket closed.");
        return false;
    }
    if (op == 9)
        return write(frame(data, 10));
    if (op == 10)
        return true;
    if ((op != 0 && op != 2) || (op == 0) != fragment) {
        down("Expected a binary WebSocket message.");
        return false;
    }
    fragment = !final;
    packets += data;
    return true;
}
void Client::read() {
    if (readScheduled)
        return;
    // Finish buffered packets before pulling more data. readPacket and readFrame
    // enforce the size limits on individual messages, regardless of burst size.
    bool pulled = false;
    for (int work = 0; work < 512; ++work) {
        if (state == State::Upgrade) {
            if (upgrade())
                continue;
        } else if (state == State::Login || online()) {
            if (readPacket())
                continue;
            if (profile.ws && (state == State::Login || online()) && readFrame())
                continue;
        }
        if ((state != State::Login && !online() && state != State::Upgrade) || !socket->bytesAvailable())
            return;
        if (pulled)
            break;
        const auto bytes = socket->read(65536);
        if (bytes.isEmpty())
            return;
        (profile.ws ? wire : packets).append(bytes);
        pulled = true;
    }
    readScheduled = true;
    QTimer::singleShot(0, this, [this] {
        readScheduled = false;
        read();
    });
}
bool Client::readPacket() {
    if (packets.size() < 2)
        return false;
    int n = 0, offset = 1;
    for (int shift = 0; shift <= 21; shift += 7) {
        if (packets.size() <= offset)
            return false;
        const int c = octet(packets, offset++);
        n |= (c & 127) << shift;
        if (!(c & 128))
            break;
        if (shift == 21) {
            down("Malformed packet length.");
            return false;
        }
    }
    if (n > maxPacket) {
        down("MQTT packet exceeds the size limit.");
        return false;
    }
    if (packets.size() < offset + n)
        return false;
    const int h = octet(packets, 0);
    const auto body = packets.mid(offset, n);
    packets.remove(0, n + offset);
    if (!handle(h, body)) {
        down("Invalid MQTT packet.");
        return false;
    }
    return online();
}
bool Client::handle(int h, const QByteArray &body) {
    int type = h >> 4;
    if (state == State::Login) {
        if (h != 0x20 || body.size() != 2 || octet(body, 0) != 0)
            return false;
        const int reason = octet(body, 1);
        if (reason) {
            const QStringList errors{"",
                                     "Unacceptable protocol version",
                                     "Identifier rejected",
                                     "Server unavailable",
                                     "Bad username or password",
                                     "Not authorized"};
            down("Connection refused: " + errors.value(reason, "Unknown reason"));
            return true;
        }
        timeout->stop();
        keepalive->start();
        state = State::Live;
        reconnect = true;
        for (const auto &f : profile.filters) {
            auto id = identifier();
            pending.insert(id, 9);
            if (!send(0x82, pairBytes(id) + part(f) + char(0)))
                return true;
        }
        emit ready();
        return true;
    }
    if (h == 0xd0 && body.isEmpty()) {
        pinging = false;
        return true;
    }
    if (body.size() < 2)
        return false;
    quint16 id = word(body, 0);
    if (!id)
        return false;
    if (type == 3) {
        const int qos = (h >> 1) & 3;
        if (qos == 3 || body.size() < 2 + id + (qos ? 2 : 0))
            return false;
        const auto name = body.mid(2, id);
        QString topic = QString::fromUtf8(name);
        if (!name.isValidUtf8() || !validTopic(topic))
            return false;
        auto payload = body.mid(2 + id + (qos ? 2 : 0));
        if (payload.size() > maxPayload)
            return false;
        Message m{topic, payload, qos, bool(h & 1)};
        if (qos) {
            id = word(body, 2 + id);
            if (!id)
                return false;
            if (qos == 2) {
                if (!incoming.contains(id)) {
                    if (incoming.size() >= 256 || buffered + body.size() > 2 * maxPacket)
                        return false;
                    buffered += payload.size() + name.size();
                    incoming[id] = m;
                }
                return send(0x50, pairBytes(id));
            }
            if (!send(0x40, pairBytes(id)))
                return false;
        }
        emit received(m);
        return true;
    }
    if (h == 0x62 && body.size() == 2) {
        if (incoming.contains(id)) {
            const auto m = incoming.take(id);
            buffered -= m.payload.size() + m.topic.toUtf8().size();
            emit received(m);
        }
        return send(0x70, pairBytes(id));
    }
    if ((h & 15) || body.size() != (type == 9 ? 3 : 2))
        return false;
    if (type == 5 && (pending.value(id) == 5 || pending.value(id) == 7)) {
        pending[id] = 7;
        return send(0x62, pairBytes(id));
    }
    if ((type == 4 || type == 7 || type == 9) && pending.value(id) == type) {
        pending.remove(id);
        if (type == 9 && octet(body, 2) >= 128)
            emit notice("The broker refused a subscription.");
        else if (type != 9)
            emit notice("Broker confirmed publication.");
        return true;
    }
    return false;
}
void Client::simulate() {
    tick = tick == 1000000000 ? 17 : tick + 1;
    const auto now = QDateTime::currentMSecsSinceEpoch() - std::max(0, 16 - tick) * 1500LL;
    const double temp = 21.5 + 1.6 * std::sin(tick / 4.0);
    const QMap<QString, QByteArray> sample{
        {"workshop/air/temperature", QByteArray::number(temp, 'f', 2)},
        {"workshop/air/humidity", QByteArray::number(48 + tick % 6)},
        {"workshop/lights/bench", tick % 8 < 4 ? "ON" : "OFF"},
        {"garden/weather",
         QJsonDocument(
             QJsonObject{{"wind", tick % 14},
                         {"rain", tick % 8 == 0},
                         {"sensor", QJsonObject{{"temperature", std::round((temp - 6) * 10) / 10}}}})
             .toJson(QJsonDocument::Compact)},
        {"garden/tank/level", QByteArray::number(92 - tick % 50)},
        {"$SYS/broker/version", "Local example"},
        {"$SYS/broker/clients/total", "1"},
        {"$SYS/broker/messages/received", QByteArray::number(tick * 8)},
        {"$SYS/broker/messages/sent", QByteArray::number(tick * 8)},
        {"$SYS/broker/subscriptions/count", QByteArray::number(profile.filters.size())}};
    for (auto it = sample.begin(); it != sample.end(); ++it)
        for (const auto &f : profile.filters)
            if (matches(f, it.key())) {
                emit received({it.key(), it.value(), 0, tick == 1, now});
                break;
            }
}
