#include "window.h"
#include <QtTest>
#include <QSslServer>

class Checks final : public QObject {
    Q_OBJECT
  private:
    static Profile local(quint16 port) {
        Profile p;
        p.host = "127.0.0.1";
        p.port = QString::number(port);
        p.client = "local-test";
        return p;
    }
    // Set SCREENSHOT_DIR to an existing folder to save the documentation images while testing.
    static bool shoot(QWidget &window, const QString &name) {
        const auto folder = qEnvironmentVariable("SCREENSHOT_DIR");
        if (folder.isEmpty())
            return true;
        QTest::qWait(50); // let the layout settle
        return window.grab().save(QDir(folder).filePath(name));
    }
    template <class T> static T *named(const QWidget &root, const QString &name) {
        for (auto w : root.findChildren<T *>())
            if (w->accessibleName() == name)
                return w;
        return nullptr;
    }
    static bool click(const QWidget &root, const QString &text) {
        for (auto b : root.findChildren<QPushButton *>())
            if (b->isVisible() && b->isEnabled() && (b->text() == text || b->accessibleName() == text)) {
                b->click();
                return true;
            }
        return false;
    }
    static bool choose(const QWidget &root, const QString &menu, const QString &action) {
        for (auto b : root.findChildren<QPushButton *>())
            if (b->accessibleName() == menu && b->isVisible() && b->menu())
                for (auto a : b->menu()->actions())
                    if (a->text() == action && a->isEnabled()) {
                        a->trigger();
                        return true;
                    }
        return false;
    }
    static QTreeWidgetItem *row(const QTreeWidget &tree, const QString &topic) {
        for (QTreeWidgetItemIterator it(const_cast<QTreeWidget *>(&tree)); *it; ++it)
            if ((*it)->data(0, Path).toString() == topic)
                return *it;
        return nullptr;
    }
    // Starts a window on the offline source, without its sample data.
    struct Desk {
        Window window{true};
        Setup *setup = window.findChild<Setup *>();
        QTreeWidget *tree = window.findChild<QTreeWidget *>("topics");
        Client *client = window.findChild<Client *>();
        TopicView *view = window.findChild<TopicView *>();
        Dashboard *dashboard = window.findChild<Dashboard *>();
        QPlainTextEdit *command = named<QPlainTextEdit>(window, "Command");
        explicit Desk(const QStringList &filters = {}) {
            window.show();
            Profile profile;
            profile.name = "Home";
            profile.demo = true;
            profile.filters = filters;
            setup->launch(profile);
        }
    };
  private slots:
    void initTestCase() { QApplication::setStyle("Fusion"); }
    void windowIcon() {
        const QIcon icon(":/icon.png");
        QVERIFY(!icon.pixmap(32).isNull());
    }
    void model() {
        QVERIFY(!validTopic("test/#"));
        QVERIFY(!validTopic(""));
        QVERIFY(validTopic("/α/温度"));
        QVERIFY(!validFilter("a/#/test"));
        QVERIFY(!validFilter("a+"));
        QVERIFY(validFilter("/+/b/#"));
        QVERIFY(!matches("#", "$SYS/broker"));
        QVERIFY(matches("$SYS/#", "$SYS/broker"));
        QVERIFY(matches("a/+/z", "a//z"));
        QVERIFY(matches("a/#", "a"));
        const Profile fresh;
        const QRegularExpression idPattern("^mqtt-dashboard-[0-9a-f]{8}$");
        QVERIFY(idPattern.match(fresh.client).hasMatch());
        auto p = local(1883);
        p.ws = true;
        p.tls = true;
        p.username = "name";
        p.password = "secret value";
        auto saved = p.json();
        QVERIFY(!QJsonDocument(saved).toJson().contains("secret value"));
        auto copy = Profile::load(saved);
        QCOMPARE(copy.uri(), "wss://127.0.0.1:1883/ws");
        QCOMPARE(copy.client, "local-test");
        QCOMPARE(copy.filters, p.filters);
        p.port = "65536";
        QVERIFY(p.problem());
        p.port = "0";
        QVERIFY(p.problem());
        p.port = "1883";
        p.host = "";
        QVERIFY(p.problem());
        History h;
        for (int i = 0; i < 111; ++i)
            h.append({"test", QByteArray::number(i)});
        QCOMPARE(h.messages.size(), 100);
        QCOMPARE(h.messages.first().payload, "11");
        // An entry above the whole budget replaces everything before it and is kept on its own.
        h.append({"test", QByteArray(18000, 'a')});
        QCOMPARE(h.messages.size(), 1);
        QCOMPARE(h.bytes, 24000);
        h.append({"test", "x"});
        QCOMPARE(h.messages.size(), 1);
        QCOMPARE(h.bytes, 4);
        auto f = numeric(R"({"v":[true,"ON","OFF","12,8",3.25],"skip":"red"})");
        QCOMPARE(f.size(), 5);
        QCOMPARE(f.value("v.0"), 1);
        QCOMPARE(f.value("v.3"), 12.8);
        QVERIFY(numeric("nan").isEmpty());
        const auto lines = difference("a\nb\nc", "a\nd\nc");
        QCOMPARE(lines.size(), 4);
        QCOMPARE(lines.at(1).kind, DiffLine::Removed);
        QCOMPARE(lines.at(2).kind, DiffLine::Added);
        QCOMPARE(lines.at(2).text, "d");
    }
    void historyEdges() {
        History h;
        h.append({"sensor", "abc"}, 4, 12);
        h.append({"sensor", "def"}, 4, 12);
        h.append({"sensor", "1234"}, 4, 12);
        QCOMPARE(h.bytes, 12);
        QCOMPARE(h.messages.size(), 2);
        QCOMPARE(h.messages.first().payload, "def");
        h.append({"sensor", "x"}, 4, 12);
        QCOMPARE(h.messages.size(), 2);
        QCOMPARE(h.messages.first().payload, "1234");
        h.append({"sensor", "1234"}, 4, 12);
        QCOMPARE(h.bytes, 12);
        QCOMPARE(h.messages.first().payload, "x");
        h.append({"sensor", "xyz"}, 4, 12);
        QCOMPARE(h.bytes, 12);
        QCOMPARE(h.messages.first().payload, "1234");
        const Message empty{"sensor", {}};
        QCOMPARE(empty.bufferCost(), 24);
        QCOMPARE(h.messages.first().bufferCost(), 32);
    }
    void displayFormats() {
        QCOMPARE(durationText(400), "0.4 s");
        QCOMPARE(durationText(12900), "12 s");
        QCOMPARE(durationText(180000), "3 min");
        QCOMPARE(durationText(7200000), "2 h");
        QCOMPARE(durationText(3 * 86400000LL), "3 days");
        QCOMPARE(ageText(-50), "now");
        QCOMPARE(ageText(2500), "2 s");
        QCOMPARE(abbreviatedNumber(999.99), "999.99");
        QCOMPARE(abbreviatedNumber(1000), "1k");
        QCOMPARE(abbreviatedNumber(-1500), "-1.5k");
        QCOMPARE(abbreviatedNumber(999600), "1M");
        QCOMPARE(abbreviatedNumber(2.25e9), "2.25B");
        QCOMPARE(abbreviatedNumber(1e15), "1000T");
        QCOMPARE(brokerStatistic("  +1.25e4 bytes"), "12.5k");
        QCOMPARE(brokerStatistic("Local example"), "Local example");
        QCOMPARE(readingText(1e-7), "1e-7");
    }
    void messageLeaves() {
        const auto found = leaves(R"({"a":[],"c":[null,{"sensor":"3,5"}],"d":false,"e":"text"})");
        QCOMPARE(found.size(), 4);
        QCOMPARE(found.at(0).path, "c.0");
        QCOMPARE(found.at(0).text, "null");
        QCOMPARE(found.at(1).path, "c.1.sensor");
        QCOMPARE(found.at(1).number.value_or(0), 3.5);
        QCOMPARE(found.at(2).text, "false");
        QVERIFY(!found.at(3).number);
        QCOMPARE(oneLineText(R"({"rain":true,"sensor":{"temperature":14.3}})"),
                 "rain: true, temperature: 14.3");
        QCOMPARE(oneLineText("two\nlines"), "two lines");
        QCOMPARE(oneLineText("{}"), "{}");
        QVERIFY(leaves("ON").first().word() && !leaves("12").first().word() && !leaves("red").first().word());
        const auto plain = leaves("hello");
        QCOMPARE(plain.size(), 1);
        QVERIFY(plain.first().path.isEmpty() && !plain.first().number);
        QVERIFY(leaves({}).isEmpty());
    }
    void commandSyntax() {
        auto c = parseCommand("workshop/lights/bench ON");
        QCOMPARE(c.topic, "workshop/lights/bench");
        QCOMPARE(c.message, "ON");
        QVERIFY(!c.problem() && !c.retain);
        c = parseCommand("a --retain --once  two  words --retain");
        QVERIFY(c.retain);
        QCOMPARE(c.qos, 2);
        QCOMPARE(c.message.trimmed(), "two  words --retain");
        c = parseCommand("\"living room/lamp\" {\"on\": true}");
        QCOMPARE(c.topic, "living room/lamp");
        QCOMPARE(c.message, "{\"on\": true}");
        c = parseCommand("a --empty");
        QVERIFY(c.empty && !c.problem());
        QVERIFY(parseCommand("a --empty x").problem());
        QVERIFY(parseCommand("").problem());
        QVERIFY(parseCommand("a").problem());
        QVERIFY(!parseCommand("a").hasTopic);
        QVERIFY(parseCommand("a/# x").problem());
        QCOMPARE(parseCommand(quotedTopic("my lamp") + " x").topic, "my lamp");
    }
    void commandBar() {
        Desk d({"#"});
        QTRY_VERIFY(row(*d.tree, "workshop/lights/bench"));
        auto list = named<QListWidget>(d.window, "Suggestions");
        auto hint = named<QLabel>(d.window, "What will be sent");
        QVERIFY(d.command && list && hint);
        d.window.activateWindow();
        d.command->setFocus();
        QTRY_VERIFY(d.command->hasFocus());
        QTest::keyClicks(d.command, "bench");
        QVERIFY(list->isVisible());
        QCOMPARE(list->count(), 1);
        QTest::keyClick(d.command, Qt::Key_Tab);
        QCOMPARE(d.command->toPlainText(), "workshop/lights/bench ");
        QVERIFY(list->count() >= 5);
        const auto suggested = list->item(0)->text();
        QVERIFY(suggested == "ON" || suggested == "OFF");
        QVERIFY(shoot(d.window, "command.png"));
        QCOMPARE(list->currentRow(), -1);
        QTest::keyClicks(d.command, "test value");
        QVERIFY(hint->text().startsWith("Sends “test value” to workshop/lights/bench"));
        QVERIFY(hint->text().contains("Now: "));
        QTest::keyClick(d.command, Qt::Key_Return);
        QVERIFY(hint->text().startsWith("Sent to workshop/lights/bench"));
        QTRY_COMPARE(row(*d.tree, "workshop/lights/bench")->text(ValueColumn), "test value");
        QCOMPARE(d.command->toPlainText(), "workshop/lights/bench ");
        QTest::keyClick(d.command, Qt::Key_Escape);
        QTest::keyClick(d.command, Qt::Key_Escape);
        QVERIFY(d.command->toPlainText().isEmpty());
        QTest::keyClick(d.command, Qt::Key_Escape);
        QTest::keyClick(d.command, Qt::Key_Up);
        QCOMPARE(d.command->toPlainText(), "workshop/lights/bench test value");
        d.command->setPlainText("workshop/lights/bench ON --retain");
        QVERIFY(hint->text().startsWith("To use --retain, put it before the message."));
        d.command->setPlainText("workshop/lights/bnch ON");
        QVERIFY(hint->text().startsWith("This topic has not been seen before"));
        QVERIFY(shoot(d.window, "typo.png"));
        d.command->setPlainText("a/b {\"on\": tru");
        QVERIFY(hint->text().startsWith("This is not valid JSON yet"));
        d.command->setPlainText("a/b {\"on\":true,\"level\":3}");
        QVERIFY(click(d.window, "Tidy JSON"));
        QVERIFY(d.command->toPlainText().contains("\n"));
    }
    void chartMath() {
        QCOMPARE(chartTicks({10.783945, 32.351835}, 146), QList<double>({15, 20, 25, 30}));
        QCOMPARE(chartTicks({0, 1}, 300), QList<double>({0, 0.2, 0.4, 0.6, 0.8, 1}));
        QCOMPARE(chartTicks({-4, -12}, 200), QList<double>({-4, -6, -8, -10, -12}));
        QCOMPARE(chartTicks({3, 3}, 500), QList<double>({3}));
        QCOMPARE(chartTicks({0, 100}, 301).size(), 11);
        QCOMPARE(chartTicks({0, 100}, 699).size(), 11);
        QCOMPARE(chartTicks({0, 100}, 700).size(), 21);
        QVERIFY(chartTicks({0, std::numeric_limits<double>::infinity()}, 600).isEmpty());
        QVERIFY(chartTicks({0, std::numeric_limits<double>::denorm_min()}, 200).isEmpty());
        auto check = [](ChartDomain domain, double bottom, double top) {
            QCOMPARE(domain.bottom, bottom);
            QCOMPARE(domain.top, top);
        };
        check(chartDomain({}), -1, 1);
        check(chartDomain({{1, 0}}), 0, 1);
        check(chartDomain({{1, 1}}), 0, 1);
        check(chartDomain({{1, 20}, {2, 20}}), 10, 30);
        check(chartDomain({{1, -8}}), -12, -4);
        check(chartDomain({{2, 3}, {1, 8}}), 3, 8);
        check(chartDomain({{2, 3}, {1, 8}}, 0, 10), 0, 10);
        const auto curve = linePath({{0, 0}, {1, 1}, {3, 7}}, 1);
        QCOMPARE(curve.elementCount(), 7);
        QCOMPARE(curve.elementAt(1).y, 2.0 / 9);
        QCOMPARE(curve.elementAt(2).y, 4.0 / 9);
        const auto peak = linePath({{0, 0}, {1, 1}, {3, 0}}, 1);
        QCOMPARE(peak.elementAt(2).y, 1.);
        QCOMPARE(peak.elementAt(4).y, 1.);
        const auto vertical = linePath({{1, 1}, {1, 2}, {2, 4}}, 1);
        QVERIFY(std::isfinite(vertical.boundingRect().height()));
        QCOMPARE(numeric(",5").value(""), 0.5);
        QCOMPARE(numeric("-1.2e2").value(""), -120);
        QVERIFY(numeric("cutOFF").isEmpty());
        QCOMPARE(numeric("Off").value("", -1), 0);
        QVERIFY(numeric("0xff").isEmpty());
        QVERIFY(numeric(" on ").isEmpty());
        QVERIFY(numeric("1,").isEmpty());
        QVERIFY(numeric("-1,4").isEmpty());
        QVERIFY(numeric("1,2e3").isEmpty());
        QVERIFY(numeric("true").isEmpty());
        QCOMPARE(numeric(R"({"ok":true})").value("ok"), 1);
    }
    void chartSettings() {
        auto parent = std::make_unique<QWidget>();
        Graph graph(parent.get(), "kitchen/air", "sensor.temp");
        graph.restore(
            {{"mode", 3}, {"interval", 3600}, {"color", "#fab220"}, {"span", 3}, {"low", 5}, {"high", 30}});
        const auto data = graph.save();
        Graph copy(parent.get(), graph.topic, graph.field);
        copy.restore(data);
        QCOMPARE(copy.save(), data);
        QCOMPARE(copy.span, 3);
        QVERIFY(!copy.automaticWidth);
        copy.restore({{"mode", 1000}, {"interval", -1}, {"span", 0}});
        QCOMPARE(copy.save()["mode"].toInt(), 4);
        QCOMPARE(copy.span, 6);
        Graph automatic(parent.get(), graph.topic, graph.field);
        copy.restore(automatic.save());
        QVERIFY(copy.automaticWidth);
        QCOMPARE(copy.save(), automatic.save());
    }
    void tcp() {
        QTcpServer server(this);
        QVERIFY2(server.listen(QHostAddress::LocalHost, 0), qPrintable(server.errorString()));
        Client c(this);
        auto p = local(server.serverPort());
        p.filters = {"#"};
        p.username = "user";
        p.password = "test";
        QSignalSpy messages(&c, &Client::received);
        QSignalSpy errors(&c, &Client::failed);
        c.start(p);
        QTRY_VERIFY(server.hasPendingConnections());
        auto socket = server.nextPendingConnection();
        QVERIFY(socket);
        QTRY_VERIFY(socket->bytesAvailable() > 10);
        auto packet = socket->readAll();
        QVERIFY(packet.mid(2).startsWith(QByteArray::fromHex("00044d51545404c2003c")));
        QVERIFY(packet.endsWith(QByteArray::fromHex("000475736572000474657374")));
        socket->write(QByteArray::fromHex("2002"));
        socket->flush();
        QVERIFY(!c.online());
        socket->write(QByteArray::fromHex("0000"));
        QTRY_VERIFY(c.online());
        QTRY_VERIFY(socket->bytesAvailable() >= 8);
        QCOMPARE(socket->readAll().toHex(), "8206000100012300");
        socket->write(QByteArray::fromHex("900300010031050001616f6b"));
        QTRY_COMPARE(messages.count(), 1);
        auto m = qvariant_cast<Message>(messages.at(0).at(0));
        QCOMPARE(m.topic, "a");
        QVERIFY(m.retained);
        QCOMPARE(m.payload, "ok");
        QVERIFY(c.publish("b", "hello", 1, true));
        QTRY_VERIFY(socket->bytesAvailable() >= 12);
        QCOMPARE(socket->readAll().toHex(), "330a000162000268656c6c6f");
        socket->write(QByteArray::fromHex("40020002"));
        QVERIFY(c.publish("a", "x", 2, false));
        QTRY_VERIFY(socket->bytesAvailable() >= 8);
        QCOMPARE(socket->readAll().toHex(), "3406000161000378");
        socket->write(QByteArray::fromHex("50020003"));
        QTRY_VERIFY(socket->bytesAvailable() >= 4);
        QCOMPARE(socket->readAll().toHex(), "62020003");
        socket->write(QByteArray::fromHex("7002000334060001610007783c06000161000778"));
        QTRY_VERIFY(socket->bytesAvailable() >= 8);
        QCOMPARE(socket->readAll().toHex(), "5002000750020007");
        QCOMPARE(messages.count(), 1);
        socket->write(QByteArray::fromHex("62020007"));
        QTRY_COMPARE(messages.count(), 2);
        QTRY_VERIFY(socket->bytesAvailable() >= 4);
        QCOMPARE(socket->readAll().toHex(), "70020007");
        QVERIFY(c.publish("a", {}, 0, true));
        QTRY_VERIFY(socket->bytesAvailable() >= 5);
        QCOMPARE(socket->readAll().toHex(), "3103000161");
        socket->write(QByteArray::fromHex("30ffffffff"));
        QTRY_COMPARE(errors.count(), 1);
        QVERIFY(!c.online());
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 2200);
        auto next = server.nextPendingConnection();
        QVERIFY(next);
        QTRY_VERIFY(next->bytesAvailable() > 0);
        next->readAll();
        next->write(QByteArray::fromHex("20020000"));
        QTRY_VERIFY(c.online());
        c.stop();
        QVERIFY(!c.online());
        QVERIFY(!c.publish("x", "y", 0, false));
    }
    void largeBatch() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        Client client(nullptr);
        auto profile = local(server.serverPort());
        profile.filters = {"#"};
        QSignalSpy failures(&client, &Client::failed);
        int received = 0;
        QByteArray last;
        QObject receiver;
        connect(&client, &Client::received, &receiver, [&](const Message &m) {
            ++received;
            last = m.payload;
        });
        client.start(profile);
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer = server.nextPendingConnection();
        QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() > 10);
        peer->readAll();
        peer->write(QByteArray::fromHex("20020000"));
        QTRY_VERIFY(peer->bytesAvailable() >= 8);
        peer->readAll();
        // A series of small packets can be much larger than the per-packet limit.
        constexpr int count = 450000;
        const auto packet = QByteArray::fromHex("301e000161") + QByteArray(27, 'x');
        peer->write(QByteArray::fromHex("9003000100") + packet.repeated(count) +
                    QByteArray::fromHex("3007000161") + "last");
        QTRY_VERIFY_WITH_TIMEOUT(received == count + 1 || !failures.isEmpty(), 15000);
        if (!failures.isEmpty())
            QFAIL(qPrintable(failures.constFirst().at(0).toString()));
        QCOMPARE(last, "last");
    }
    void pingAndRefusal() {
        QTcpServer server(this);
        QVERIFY(server.listen(QHostAddress::LocalHost));
        Client client(this);
        QSignalSpy failures(&client, &Client::failed);
        auto p = local(server.serverPort());
        p.filters.clear();
        client.start(p);
        QTRY_VERIFY(server.hasPendingConnections());
        auto denied = server.nextPendingConnection();
        QTRY_VERIFY(denied->bytesAvailable() > 0);
        denied->write(QByteArray::fromHex("20020005"));
        QTRY_COMPARE(failures.count(), 1);
        QCOMPARE(failures.first().first().toString(), "Connection refused: Not authorized");
        client.start(p);
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer = server.nextPendingConnection();
        QTRY_VERIFY(peer->bytesAvailable() > 0);
        peer->readAll();
        peer->write(QByteArray::fromHex("20020000"));
        QTRY_VERIFY(client.online());
        QTimer *ping = nullptr;
        for (auto timer : client.findChildren<QTimer *>())
            if (timer->isActive() && timer->interval() == 60000)
                ping = timer;
        if (!ping)
            QFAIL("Expected an active 60-second MQTT ping timer");
        const auto originalId = ping->id();
        QVERIFY(client.publish("a", "1", 0, false));
        QVERIFY(ping->id() != originalId);
        QTRY_VERIFY(peer->bytesAvailable() >= 6);
        peer->readAll();
        // Drive the real timer's timeout signal to avoid a two-minute wait.
        QVERIFY(QMetaObject::invokeMethod(ping, "timeout"));
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        QCOMPARE(peer->readAll().toHex(), "c000");
        peer->write(QByteArray::fromHex("d000300400016178"));
        QSignalSpy messages(&client, &Client::received);
        QTRY_COMPARE(messages.count(), 1);
        QVERIFY(QMetaObject::invokeMethod(ping, "timeout"));
        QTRY_VERIFY(peer->bytesAvailable() >= 2);
        QCOMPARE(peer->readAll().toHex(), "c000");
        QVERIFY(QMetaObject::invokeMethod(ping, "timeout"));
        QCOMPARE(failures.count(), 2);
        QVERIFY(!client.online());
        QVERIFY(!ping->isActive());
        client.stop();
    }
    void webSocket() {
        QTcpServer peer(this);
        QVERIFY(peer.listen(QHostAddress::LocalHost));
        Client c(this);
        auto p = local(peer.serverPort());
        p.ws = true;
        p.path = "test";
        p.filters.clear();
        c.start(p);
        QSignalSpy messages(&c, &Client::received);
        QTRY_VERIFY(peer.hasPendingConnections());
        auto socket = peer.nextPendingConnection();
        QVERIFY(socket);
        QTRY_VERIFY(socket->bytesAvailable() > 0);
        auto req = socket->readAll();
        QVERIFY(req.startsWith("GET /test HTTP/1.1"));
        QByteArray key;
        for (const auto &line : req.split('\n'))
            if (line.startsWith("Sec-WebSocket-Key:"))
                key = line.mid(18).trimmed();
        QVERIFY(!key.isEmpty());
        auto reply =
            QCryptographicHash::hash(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1)
                .toBase64();
        socket->write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
                      "Upgrade\r\nSec-WebSocket-Protocol: mqtt\r\nSec-WebSocket-Accept: " +
                      reply + "\r\n\r\n");
        QTRY_VERIFY(socket->bytesAvailable() > 5);
        auto bytes = socket->readAll();
        QCOMPARE(quint8(bytes.at(0)), 130);
        QVERIFY(quint8(bytes.at(1)) & 128);
        socket->write(QByteArray::fromHex("820420020000020230048003000161820178"));
        QTRY_VERIFY(c.online());
        QTRY_COMPARE(messages.count(), 1);
        QCOMPARE(qvariant_cast<Message>(messages.at(0).at(0)).payload, "x");
        socket->write(QByteArray::fromHex("890178"));
        QTRY_VERIFY(socket->bytesAvailable() > 0);
        QCOMPARE(socket->readAll().left(2).toHex(), "8a81");
        c.stop();
    }
    void tls() {
        QVERIFY(QSslSocket::supportsSsl());
        QTemporaryDir directory(QDir::currentPath() + "/tls-XXXXXX");
        QVERIFY(directory.isValid());
        const auto certPath = directory.filePath("server.pem"), keyPath = directory.filePath("server.key");
        QProcess gen(this);
        gen.start("openssl",
                  {"req", "-x509", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=localhost", "-addext",
                   "subjectAltName=IP:127.0.0.1,DNS:localhost", "-addext", "extendedKeyUsage=serverAuth",
                   "-days", "1", "-keyout", keyPath, "-out", certPath});
        QVERIFY(gen.waitForFinished(7000));
        QCOMPARE(gen.exitCode(), 0);
        QFile pem(certPath), key(keyPath);
        QVERIFY(pem.open(QIODevice::ReadOnly));
        QVERIFY(key.open(QIODevice::ReadOnly));
        auto ssl = QSslConfiguration::defaultConfiguration();
        ssl.setLocalCertificate(QSslCertificate(pem.readAll()));
        ssl.setPrivateKey(QSslKey(key.readAll(), QSsl::Rsa));
        ssl.setPeerVerifyMode(QSslSocket::VerifyNone);
        QSslServer server(this);
        server.setSslConfiguration(ssl);
        QVERIFY(server.listen(QHostAddress::LocalHost));
        auto p = local(server.serverPort());
        p.tls = true;
        Client c(this);
        QSignalSpy failures(&c, &Client::failed);
        c.start(p);
        QTRY_VERIFY(!failures.isEmpty());
        QVERIFY(!c.online());
        p.ca = certPath;
        c.start(p);
        // The refused connection may still be queued, so look for the one that sends something.
        QTcpSocket *peer = nullptr;
        const auto greeted = [&] {
            while (auto next = server.nextPendingConnection())
                peer = next;
            return peer && peer->bytesAvailable() > 0;
        };
        QTRY_VERIFY_WITH_TIMEOUT(greeted() || failures.size() > 1, 5000);
        QVERIFY2(greeted(), qPrintable(failures.last().at(0).toString()));
        peer->write(QByteArray::fromHex("20020000"));
        QTRY_VERIFY(c.online());
        c.stop();
    }
    void saveWithoutSecretStore() {
        if (canStoreSecrets)
            QSKIP("This platform stores passwords.");
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto format = QSettings::defaultFormat();
        const auto organization = QCoreApplication::organizationName();
        const auto restore = qScopeGuard([format, organization] {
            QSettings::setDefaultFormat(format);
            QCoreApplication::setOrganizationName(organization);
        });
        QCoreApplication::setOrganizationName("MQTT Dashboard tests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        Setup setup(nullptr, false);
        QSignalSpy notices(&setup, &Setup::notify);
        QLineEdit *host = nullptr, *password = nullptr;
        for (auto edit : setup.findChildren<QLineEdit *>()) {
            if (edit->accessibleName() == "Address")
                host = edit;
            if (edit->accessibleName() == "Password")
                password = edit;
        }
        QPushButton *save = nullptr;
        for (auto button : setup.findChildren<QPushButton *>())
            if (button->text() == "Save")
                save = button;
        QVERIFY(host && password && save);
        // The second starter connection is the editable one.
        setup.findChild<QListWidget *>("profilesList")->setCurrentRow(1);
        host->setText("broker.example.com");
        password->setText("not-stored");
        save->click();
        const auto problem = setup.findChild<QLabel *>("error");
        QVERIFY(problem);
        QVERIFY2(!problem->isVisibleTo(&setup), qPrintable(problem->text()));
        QCOMPARE(notices.count(), 1);
        QVERIFY(notices.first().first().toString().contains("until you quit"));
        QCOMPARE(password->text(), "not-stored");
        const auto raw = QSettings().value("profiles").toByteArray();
        QVERIFY(raw.contains("broker.example.com"));
        QVERIFY(!raw.contains("not-stored"));
        const auto saved = Profile::load(QJsonDocument::fromJson(raw).array().at(1).toObject());
        QVERIFY(!saved.stored);
    }
    void remembering() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto format = QSettings::defaultFormat();
        const auto organization = QCoreApplication::organizationName();
        const auto restore = qScopeGuard([format, organization] {
            QSettings::setDefaultFormat(format);
            QCoreApplication::setOrganizationName(organization);
        });
        QCoreApplication::setOrganizationName("MQTT Dashboard tests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        {
            Window window;
            window.show();
            QVERIFY(click(window, "Open the example"));
            auto tree = window.findChild<QTreeWidget *>("topics");
            QTRY_VERIFY(row(*tree, "garden/tank/level"));
            tree->setCurrentItem(row(*tree, "garden/tank/level"));
            QVERIFY(click(window, "Pin to dashboard"));
        }
        Window window;
        window.show();
        QVERIFY(click(window, "Open the example"));
        QTRY_COMPARE(window.findChild<Dashboard *>()->count(), 1);
    }
    void storedAndPlainText() {
        Desk d;
        d.client->received({"door", "open", 0, true});
        QTRY_VERIFY(row(*d.tree, "door"));
        QVERIFY(row(*d.tree, "door")->data(0, Stored).toBool());
        d.tree->setCurrentItem(row(*d.tree, "door"));
        QVERIFY(click(d.window, "Pin to dashboard"));
        auto card = d.dashboard->findChild<QLabel *>("cardValue");
        auto state = d.dashboard->findChild<QLabel *>("state");
        QVERIFY(card && state);
        QCOMPARE(card->text(), "open");
        QCOMPARE(state->text(), "stored");
        d.client->received({"door", "closed"});
        QTRY_COMPARE(card->text(), "closed");
        QCOMPARE(state->text(), "now");
        QVERIFY(!row(*d.tree, "door")->data(0, Stored).toBool());
        QVERIFY(click(d.window, "Dashboard (1)"));
        d.client->received({"lab/speed", "12"});
        QTRY_VERIFY(row(*d.tree, "lab/speed"));
        d.tree->setCurrentItem(row(*d.tree, "lab/speed"));
        d.client->received({"lab/speed", "15"});
        QVERIFY(click(d.window, "Topics"));
        QVERIFY(click(d.window, "Pin to dashboard"));
        QVERIFY(click(d.window, "Dashboard (2)"));
        QVERIFY(shoot(d.window, "text.png"));
    }
    void connections() {
        Window window(true);
        window.show();
        auto list = window.findChild<QListWidget *>("profilesList");
        QVERIFY(list);
        QCOMPARE(list->count(), 2);
        QVERIFY(shoot(window, "start.png"));
        list->setCurrentRow(1);
        auto address = named<QLineEdit>(window, "Address");
        auto port = named<QLineEdit>(window, "Port");
        QVERIFY(address && port && address->isVisible());
        QCOMPARE(address->text(), "localhost");
        for (auto box : window.findChildren<QCheckBox *>())
            if (box->text().startsWith("Encrypt")) {
                box->setChecked(true);
                QCOMPARE(port->text(), "8883");
                box->setChecked(false);
                QCOMPARE(port->text(), "1883");
            }
        QVERIFY(click(window, "More options"));
        QVERIFY(named<QLineEdit>(window, "Client ID")->isVisible());
        QVERIFY(shoot(window, "connection.png"));
        address->clear();
        QVERIFY(click(window, "Connect"));
        QVERIFY(window.findChild<QLabel *>("error")->isVisible());
        list->setCurrentRow(0);
        QVERIFY(click(window, "Open the example"));
        QVERIFY(!window.findChild<Setup *>()->isVisible());
        QVERIFY(click(window, "Disconnect"));
        QVERIFY(window.findChild<Setup *>()->isVisible());
        QCOMPARE(window.findChild<QTreeWidget *>("topics")->topLevelItemCount(), 0);
    }
    void exploring() {
        Desk d({"#", "$SYS/#"});
        QTRY_VERIFY(row(*d.tree, "garden/weather"));
        QTRY_VERIFY(row(*d.tree, "$SYS"));
        QCOMPARE(d.tree->topLevelItem(d.tree->topLevelItemCount() - 1)->text(0), "Broker information");
        d.tree->setCurrentItem(row(*d.tree, "garden/weather"));
        auto values = named<QTreeWidget>(d.window, "Values");
        QVERIFY(values && values->isVisible());
        QCOMPARE(values->topLevelItemCount(), 3);
        QCOMPARE(values->topLevelItem(1)->text(0), "sensor.temperature");
        values->setCurrentItem(values->topLevelItem(1));
        QCOMPARE(d.view->field(), "sensor.temperature");
        QTest::qWait(1400);
        QVERIFY(shoot(d.window, "topics.png"));
        QVERIFY(click(d.window, "Pin to dashboard"));
        QCOMPARE(d.dashboard->count(), 1);
        QVERIFY(click(d.window, "Show on dashboard"));
        QVERIFY(d.dashboard->isVisible());
        QVERIFY(click(d.window, "Topics"));
        d.tree->setCurrentItem(row(*d.tree, "workshop/air/temperature"));
        QVERIFY(!values->isVisible());
        QVERIFY(click(d.window, "Pin to dashboard"));
        auto history = named<QTreeWidget>(d.window, "Earlier messages");
        QVERIFY(history && history->topLevelItemCount() > 10);
        QTest::qWait(100);
        QVERIFY(shoot(d.window, "value.png"));
        d.tree->setCurrentItem(row(*d.tree, "garden/tank/level"));
        QVERIFY(click(d.window, "Pin to dashboard"));
        d.tree->setCurrentItem(row(*d.tree, "garden/weather"));
        values->setCurrentItem(values->topLevelItem(2));
        QVERIFY(click(d.window, "Pin to dashboard"));
        d.tree->setCurrentItem(row(*d.tree, "workshop"));
        QVERIFY(values->isVisible());
        QCOMPARE(values->topLevelItemCount(), 3);
        QCOMPARE(values->topLevelItem(0)->text(0), "air/humidity");
        QTest::qWait(100);
        QVERIFY(shoot(d.window, "group.png"));
        d.tree->setCurrentItem(row(*d.tree, "workshop/lights/bench"));
        QVERIFY(click(d.window, "Pin to dashboard"));
        QVERIFY(shoot(d.window, "state.png"));
        QVERIFY(click(d.window, "Dashboard (5)"));
        QTRY_VERIFY(
            std::ranges::any_of(d.dashboard->findChildren<QLabel *>("cardValue"),
                                [](const QLabel *l) { return l->text() == "ON" || l->text() == "OFF"; }));
        QTest::qWait(2700);
        QVERIFY(shoot(d.window, "dashboard.png"));
        QVERIFY(choose(d.window, "Options for this card", "Remove from dashboard"));
        QCOMPARE(d.dashboard->count(), 4);
    }
    void searching() {
        Desk d;
        d.client->received({"kitchen/lamp", "Blue"});
        d.client->received({"hall/lamp", "Red"});
        QTRY_VERIFY(row(*d.tree, "hall/lamp"));
        auto search = d.window.findChild<QLineEdit *>("search");
        QVERIFY(search);
        search->setText("BLUE");
        QVERIFY(row(*d.tree, "hall")->isHidden());
        QVERIFY(!row(*d.tree, "kitchen/lamp")->isHidden());
        search->setText("Lamp");
        QVERIFY(!row(*d.tree, "hall")->isHidden());
        search->setText("nothing like this");
        QVERIFY(row(*d.tree, "kitchen")->isHidden());
        search->clear();
        QVERIFY(!row(*d.tree, "kitchen")->isHidden());
    }
    void comparing() {
        Desk d;
        const auto start = QDateTime::currentMSecsSinceEpoch() - 241000;
        d.client->received({"room", R"({"t":20,"on":true})", 0, false, start});
        d.client->received({"room", R"({"t":21,"on":true})", 0, false, start + 120000});
        d.client->received({"room", R"({"t":22,"on":true})", 1, true, start + 240000});
        QTRY_VERIFY(row(*d.tree, "room"));
        d.tree->setCurrentItem(row(*d.tree, "room"));
        auto values = named<QTreeWidget>(d.window, "Values");
        auto history = named<QTreeWidget>(d.window, "Earlier messages");
        auto message = named<QTextBrowser>(d.window, "Message");
        QVERIFY(values && history && message);
        QCOMPARE(values->topLevelItem(0)->text(2), "same");
        QCOMPARE(values->topLevelItem(1)->text(1), "22");
        QCOMPARE(values->topLevelItem(1)->text(2), "21");
        QCOMPARE(history->topLevelItemCount(), 3);
        QCOMPARE(history->topLevelItem(0)->text(1), "2 min");
        QVERIFY(message->toPlainText().contains("−     \"t\": 21"));
        history->setCurrentItem(history->topLevelItem(2));
        QTest::keyClick(history, Qt::Key_Return);
        QVERIFY(message->toPlainText().contains("−     \"t\": 20"));
        QVERIFY(message->toPlainText().contains("+     \"t\": 22"));
        named<QComboBox>(d.window, "Show message as")->setCurrentIndex(2);
        QCOMPARE(message->toPlainText(), R"({"t":22,"on":true})");
    }
    void liveUpdates() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        Window window(true);
        window.show();
        auto tree = window.findChild<QTreeWidget *>("topics");
        auto profile = local(server.serverPort());
        profile.filters = {"#"};
        window.findChild<Setup *>()->launch(profile);
        QTRY_VERIFY(server.hasPendingConnections());
        auto peer = server.nextPendingConnection();
        QVERIFY(peer);
        QTRY_VERIFY(peer->bytesAvailable() > 10);
        peer->readAll();
        peer->write(QByteArray::fromHex("20020000"));
        QTRY_VERIFY(peer->bytesAvailable() >= 8);
        peer->readAll();
        auto packet = [](const QByteArray &topic, const QByteArray &payload, bool retained = false) {
            const auto body = QByteArray(1, '\0') + char(topic.size()) + topic + payload;
            return QByteArray(1, retained ? 0x31 : 0x30) + char(body.size()) + body;
        };
        peer->write(QByteArray::fromHex("9003000100") + packet("lab/temp", "11", true));
        QTRY_VERIFY(row(*tree, "lab/temp"));
        auto item = row(*tree, "lab/temp");
        tree->setCurrentItem(item);
        auto value = window.findChild<QLabel *>("value");
        QVERIFY(value);
        QCOMPARE(value->text(), "11");
        QVERIFY(click(window, "Pin to dashboard"));
        auto card = window.findChild<QLabel *>("cardValue");
        QVERIFY(card);
        QByteArray burst;
        for (int i = 0; i < 1100; ++i)
            burst += packet("lab/temp", QByteArray::number(i));
        peer->write(burst);
        QTRY_COMPARE(item->text(ValueColumn), "1099");
        QCOMPARE(value->text(), "1099");
        QTRY_COMPARE(card->text(), "1099");
        QCOMPARE(named<QTreeWidget>(window, "Earlier messages")->topLevelItemCount(), 100);
        QCOMPARE(tree->currentItem(), item);
        // Groups the user closed stay closed while messages arrive.
        item->parent()->setExpanded(false);
        peer->write(packet("lab/temp", "44"));
        QTRY_COMPARE(item->text(ValueColumn), "44");
        QVERIFY(!item->parent()->isExpanded());
        auto banner = window.findChild<QFrame *>("banner");
        QVERIFY(banner && !banner->isVisible());
        peer->abort();
        QTRY_VERIFY(banner->isVisible());
        QVERIFY(banner->findChild<QLabel *>()->text().startsWith("The connection was lost"));
        QVERIFY(shoot(window, "lost.png"));
    }
    void pausing() {
        Desk d;
        d.client->received({"a", "1"});
        QTRY_VERIFY(row(*d.tree, "a"));
        QVERIFY(click(d.window, "Pause"));
        d.client->received({"a", "2"});
        QTest::qWait(400);
        QCOMPARE(row(*d.tree, "a")->text(ValueColumn), "1");
        auto text = d.window.findChild<QFrame *>("banner")->findChild<QLabel *>();
        QCOMPARE(text->text(), "Paused. 1 new message is waiting.");
        const Message large{"big", QByteArray(maxPayload, 'x')};
        for (int i = 0; i < 12; ++i)
            d.client->received(large);
        QTRY_VERIFY(text->text().startsWith("Too many messages"));
        QVERIFY(click(d.window, "Resume"));
        QTRY_COMPARE(row(*d.tree, "a")->text(ValueColumn), "2");
        QVERIFY(!text->isVisible());
    }
    void steadyList() {
        Desk d;
        const auto y = [&d](const QString &topic) {
            return d.tree->visualItemRect(row(*d.tree, topic)).top();
        };
        const auto send = [&d](const QString &topic, const QByteArray &value = "1") {
            d.client->received({topic, value});
        };
        QTest::qWait(400);
        for (int i = 0; i < 6; ++i)
            send("m/" + QString::number(i));
        QTRY_VERIFY(row(*d.tree, "m/5"));
        // A short list has nothing to scroll, and still the picked row must stay.
        d.tree->setCurrentItem(row(*d.tree, "m/3"));
        const int picked = y("m/3");
        QVERIFY(picked > 0);
        for (int i = 0; i < 4; ++i)
            send("a" + QString::number(i) + "/x");
        QTRY_VERIFY(row(*d.tree, "a3/x"));
        QCOMPARE(y("m/3"), picked);
        // More topics in its own group: the group would close by itself with nothing picked.
        for (int i = 0; i < 40; ++i)
            send("m/" + QString::number(100 + i));
        QTRY_VERIFY(row(*d.tree, "m/139"));
        QVERIFY(row(*d.tree, "m")->isExpanded());
        QCOMPARE(y("m/3"), picked);
        for (int i = 0; i < 60; ++i)
            send("b" + QString::number(i));
        QTRY_VERIFY(row(*d.tree, "b59"));
        QCOMPARE(y("m/3"), picked);
        for (int i = 0; i < 30; ++i)
            send("b" + QString::number(i), {});
        QTRY_VERIFY(!row(*d.tree, "b29"));
        QCOMPARE(y("m/3"), picked);
        // Out of sight, the rows being read stay instead.
        auto bar = d.tree->verticalScrollBar();
        bar->setValue(bar->maximum() / 2);
        d.tree->scrollToItem(row(*d.tree, "m/130"), QAbstractItemView::PositionAtTop);
        const int reading = y("m/130");
        for (int i = 0; i < 20; ++i)
            send("c" + QString::number(i));
        QTRY_VERIFY(row(*d.tree, "c19"));
        QCOMPARE(y("m/130"), reading);
        // The user is always free to scroll.
        bar->setValue(0);
        QTest::qWait(400);
        QCOMPARE(bar->value(), 0);
    }
    void steadyBanner() {
        Desk d;
        for (int i = 0; i < 60; ++i)
            d.client->received({"t" + QString::number(i), "1"});
        QTRY_VERIFY(row(*d.tree, "t59"));
        auto banner = d.window.findChild<QFrame *>("banner");
        auto bar = d.tree->verticalScrollBar();
        // At the top of the list and at its very end.
        for (const int value : {0, bar->maximum()}) {
            bar->setValue(value);
            const auto item = d.tree->itemAt(40, d.tree->viewport()->height() / 2);
            QVERIFY(item);
            d.tree->setCurrentItem(item);
            const auto y = [&] {
                return d.tree->viewport()->mapTo(&d.window, d.tree->visualItemRect(item).topLeft()).y();
            };
            const int before = y();
            emit d.client->failed("The remote host closed the connection", true);
            QTRY_VERIFY(banner->isVisible());
            QTest::qWait(400);
            QCOMPARE(y(), before);
            QVERIFY(shoot(d.window, "banner.png"));
            emit d.client->ready();
            QTRY_VERIFY(!banner->isVisible());
            QTest::qWait(400);
            QCOMPARE(y(), before);
        }
    }
    void steadyOrder() {
        Desk d;
        QVERIFY(QMetaObject::invokeMethod(&d.window, [&d] { d.tree->setFocus(); }));
        QTimer::singleShot(0, &d.window, [] {
            auto dialog = QApplication::activeModalWidget();
            named<QComboBox>(*dialog, "Sort topics by")->setCurrentIndex(2);
            click(*dialog, "Done");
        });
        QVERIFY(click(d.window, "Settings"));
        d.client->received({"one", "1"});
        d.client->received({"two", "1"});
        QTRY_VERIFY(row(*d.tree, "two"));
        d.tree->setCurrentItem(row(*d.tree, "one"));
        const auto index = [&d](const QString &topic) {
            return d.tree->indexOfTopLevelItem(row(*d.tree, topic));
        };
        const int before = index("one");
        QVERIFY(before < index("two"));
        for (int i = 0; i < 50; ++i)
            d.client->received({"two", QByteArray::number(i)});
        QTRY_COMPARE(row(*d.tree, "two")->text(ValueColumn), "49");
        QCOMPARE(index("one"), before);
        QTest::keyClick(d.tree, Qt::Key_Escape);
        QVERIFY(index("two") < index("one"));
    }
    void topicFlash() {
        Desk d;
        d.client->received({"lab/a", "21"});
        d.client->received({"lab/b", "47"});
        QTRY_VERIFY(row(*d.tree, "lab/b"));
        const auto background = [&d](const QString &topic) {
            auto rect = d.tree->visualItemRect(row(*d.tree, topic));
            const int x = d.tree->columnViewportPosition(AgeColumn) - 20;
            return d.tree->viewport()->grab(QRect(x, rect.center().y(), 1, 1)).toImage().pixelColor(0, 0);
        };
        QTest::qWait(topicFlashMs + 100);
        const auto quiet = background("lab/a");
        d.client->received({"lab/a", "22"});
        d.client->received({"lab/b", "47"});
        QTRY_COMPARE(row(*d.tree, "lab/a")->text(ValueColumn), "22");
        QVERIFY(background("lab/a") != quiet);
        QCOMPARE(background("lab/b"), quiet);
        QTRY_COMPARE_WITH_TIMEOUT(background("lab/a"), quiet, topicFlashMs + 500);
    }
    void fullHistoryUpdates() {
        Desk d;
        // Share one payload across topics to fill the encoded byte budget with little real memory.
        const QByteArray large(maxPayload - 2, 'x');
        for (int i = 0; i < 18; ++i)
            d.client->received({"t" + QString::number(i), large});
        QTRY_COMPARE(d.tree->topLevelItemCount(), 18);
        d.client->received({"t0", QByteArray(100, 'y')});
        QTRY_COMPARE(row(*d.tree, "t0")->text(ValueColumn), QString(100, 'y'));
        d.client->received({"t0", "latest"});
        QTRY_COMPARE(row(*d.tree, "t0")->text(ValueColumn), "latest");
        // Opening a very large message must not freeze the window.
        QElapsedTimer opening;
        opening.start();
        d.tree->setCurrentItem(row(*d.tree, "t5"));
        QCoreApplication::processEvents();
        QVERIFY2(opening.elapsed() < 2000, qPrintable(QString::number(opening.elapsed())));
        QVERIFY(named<QTextBrowser>(d.window, "Message")->toPlainText().endsWith("copies it all."));
    }
    void clearing() {
        Desk d({"#"});
        for (int i = 0; i < 52; ++i)
            d.client->received({"many/" + QString::number(i), "x"});
        QTRY_VERIFY(row(*d.tree, "many/51"));
        d.tree->setCurrentItem(row(*d.tree, "many"));
        QStringList proposed;
        const auto answer = [&proposed](const QString &text) {
            auto dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            proposed = dialog->detailedText().split('\n');
            for (auto b : dialog->buttons())
                if (b->text().remove('&') == text)
                    return b->click();
            dialog->reject();
        };
        const QString more = "More actions for this topic", action = "Clear all stored values in this group…";
        QTimer::singleShot(0, &d.window, [&] { answer("Cancel"); });
        QVERIFY(choose(d.window, more, action));
        QCOMPARE(proposed.size(), 50);
        QCOMPARE(proposed.at(2), "many/2");
        QCOMPARE(row(*d.tree, "many")->childCount(), 52);
        QTimer::singleShot(0, &d.window, [&] { answer("Clear"); });
        QVERIFY(choose(d.window, more, action));
        QTRY_COMPARE(row(*d.tree, "many")->childCount(), 2);
    }
    void settings() {
        Desk d({"#"});
        QTRY_VERIFY(row(*d.tree, "garden/weather"));
        const auto during = [&d](auto action) {
            QTimer::singleShot(0, &d.window, [action] {
                if (auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    action(*dialog);
                    dialog->accept();
                }
            });
            return click(d.window, "Settings");
        };
        QVERIFY(during([](QDialog &dialog) {
            named<QComboBox>(dialog, "Appearance")->setCurrentIndex(2);
            shoot(dialog, "settings.png");
        }));
        QVERIFY(theme().dark);
        d.tree->setCurrentItem(row(*d.tree, "garden/weather"));
        QTest::qWait(1400);
        QVERIFY(shoot(d.window, "dark.png"));
        QVERIFY(during([](QDialog &dialog) { named<QComboBox>(dialog, "Appearance")->setCurrentIndex(1); }));
        QVERIFY(!theme().dark);
    }
};
QTEST_MAIN(Checks)
#include "tests.moc"
