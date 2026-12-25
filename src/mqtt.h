#pragma once
#include "core.h"
#include <QtNetwork>

class Client final : public QObject {
    Q_OBJECT
  public:
    explicit Client(QObject *parent);
    void start(Profile options);
    void stop();
    bool online() const;
    bool publish(const QString &topic, const QByteArray &payload, int qos, bool retain);
  signals:
    void ready();
    void failed(QString reason, bool retrying);
    void received(Message message);
    void notice(QString text);

  private:
    enum class State { Idle, Opening, Upgrade, Login, Live, Waiting };
    State state = State::Idle;
    Profile profile;
    QSslSocket *socket;
    QTimer *timeout, *retry, *keepalive, *simulation;
    bool reconnect = false, pinging = false, fragment = false, readScheduled = false;
    QByteArray wire, packets, accept;
    quint16 serial = 0;
    QHash<quint16, int> pending;
    QHash<quint16, Message> incoming;
    qsizetype buffered = 0;
    int tick = 0;
    void open();
    void down(const QString &reason);
    void connected();
    void login();
    void read();
    void simulate();
    bool send(int header, const QByteArray &body);
    bool write(const QByteArray &bytes);
    bool upgrade();
    bool readFrame();
    bool readPacket();
    bool handle(int header, const QByteArray &body);
    quint16 identifier();
};
