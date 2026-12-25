#include "setup.h"

namespace {
// The connection's name, with where it leads below in a quieter colour.
class ConnectionPainter final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override {
        return {120, 2 * option.fontMetrics.height() + 18};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const auto &t = theme();
        const auto lines = index.data().toString().split('\n');
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool selected = option.state & QStyle::State_Selected;
        if (selected || option.state & QStyle::State_MouseOver) {
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? t.selected : t.line);
            p->drawRoundedRect(option.rect, 6, 6);
        }
        const auto r = option.rect.adjusted(10, 8, -10, -8);
        auto font = option.font;
        font.setWeight(selected ? QFont::DemiBold : QFont::Normal);
        p->setFont(font);
        p->setPen(t.ink);
        p->drawText(r, Qt::AlignLeft | Qt::AlignTop,
                    p->fontMetrics().elidedText(lines.value(0), Qt::ElideRight, r.width()));
        font.setWeight(QFont::Normal);
        font.setPixelSize(std::max(11, QFontInfo(font).pixelSize() - 2));
        p->setFont(font);
        p->setPen(t.muted);
        p->drawText(r, Qt::AlignLeft | Qt::AlignBottom,
                    p->fontMetrics().elidedText(lines.value(1), Qt::ElideRight, r.width()));
        p->restore();
    }
};
// As tall as its content when there is room, so that what follows can sit right below it.
class Page final : public QScrollArea {
  public:
    explicit Page(QWidget *parent) : QScrollArea(parent) {
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }
    int heightForWidth(int width) const override { return widget()->heightForWidth(width); }
};
} // namespace

Setup::Setup(QWidget *parent, bool temporary) : QWidget(parent), isolated(temporary) {
    setObjectName("page");
    setAttribute(Qt::WA_StyledBackground);
    auto row = stack<QHBoxLayout>(this);
    auto side = new QWidget(this);
    side->setObjectName("sidebar");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(280);
    auto left = stack(side, 16, 10);
    left->setContentsMargins(12, 24, 12, 16);
    auto caption = label(side, "Connections", "title");
    caption->setContentsMargins(8, 0, 0, 0);
    left->addWidget(caption);
    list = new QListWidget(side);
    list->setObjectName("profilesList");
    list->setAccessibleName("Saved connections");
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideRight);
    list->setItemDelegate(new ConnectionPainter(list));
    list->setMouseTracking(true);
    list->setSpacing(1);
    left->addWidget(list, 1);
    add = button(side, "New connection");
    add->setIcon(icon(Symbol::Add));
    left->addWidget(add);
    row->addWidget(side);

    auto right = new QWidget(this);
    row->addWidget(right, 1);
    outer = stack(right);
    scroll = new Page(right);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto content = new QWidget(scroll);
    content->setObjectName("content");
    auto centre = stack<QHBoxLayout>(content, 32);
    auto narrow = new QWidget(content);
    narrow->setMaximumWidth(600);
    centre->addWidget(narrow, 1);
    centre->addStretch();
    auto body = stack(narrow, 0, 16);
    heading = label(narrow, {}, "display");
    heading->setWordWrap(true);
    body->addWidget(heading);
    example = new QWidget(narrow);
    auto text = stack(example, 0, 8);
    auto explanation = label(example,
                             "See how everything works with made-up readings from a garden and a workshop. "
                             "It runs on this computer and needs no broker.",
                             "muted");
    explanation->setWordWrap(true);
    text->addWidget(explanation);
    body->addWidget(example);
    form = new QWidget(narrow);
    makeForm(stack(form, 0, 16));
    body->addWidget(form);
    body->addStretch();
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    auto footer = new QWidget(right);
    auto bottom = stack(footer, 0, 8);
    bottom->setContentsMargins(32, 12, 32, 20);
    problem = label(footer, {}, "error");
    problem->setWordWrap(true);
    problem->hide();
    bottom->addWidget(problem);
    auto actions = new QHBoxLayout;
    actions->setSpacing(10);
    connectButton = button(footer, "Connect", "primary");
    save = button(footer, "Save");
    unsaved = label(footer, "Changes not saved", "caption");
    unsaved->hide();
    remove = button(footer, "Delete connection…", "danger");
    actions->addWidget(connectButton);
    actions->addWidget(save);
    actions->addWidget(unsaved);
    actions->addStretch();
    actions->addWidget(remove);
    bottom->addLayout(actions);
    outer->addWidget(footer);
    outer->addStretch();

    connect(add, &QPushButton::clicked, this, &Setup::create);
    connect(remove, &QPushButton::clicked, this, &Setup::erase);
    connect(save, &QPushButton::clicked, this, &Setup::persist);
    connect(connectButton, &QPushButton::clicked, this, &Setup::toggle);
    connect(list, &QListWidget::currentRowChanged, this, &Setup::select);
    connect(list, &QListWidget::itemDoubleClicked, this, &Setup::toggle);
    for (auto e : {name, host, port, user, password, path, clientId})
        connect(e, &QLineEdit::textChanged, this, &Setup::updateProfile);
    for (auto e : {verify, tls})
        connect(e, &QCheckBox::toggled, this, &Setup::updateProfile);
    connect(protocol, &QComboBox::currentIndexChanged, this, &Setup::updateProfile);
    load();
}
void Setup::makeForm(QVBoxLayout *column) {
    name = input(form, "Name", "For example Home");
    column->addWidget(labelled(form, "Name", name));
    auto place = new QHBoxLayout;
    place->setSpacing(12);
    host = input(form, "Address", "192.168.1.10 or broker.example.com");
    port = input(form, "Port", "1883");
    port->setValidator(new QIntValidator(1, 65535, port));
    port->setMaximumWidth(110);
    place->addWidget(labelled(form, "Address", host,
                              "The computer or device that runs your MQTT broker, such as a home "
                              "automation server."),
                     1);
    place->addWidget(labelled(form, "Port", port));
    column->addLayout(place);
    auto login = new QHBoxLayout;
    login->setSpacing(12);
    user = input(form, "Username", "Leave empty if not needed");
    password = input(form, "Password");
    password->setEchoMode(QLineEdit::Password);
    eye = iconButton(form, Symbol::Eye, "Show password");
    auto secret = new QWidget(form);
    auto secretRow = stack<QHBoxLayout>(secret, 0, 4);
    secretRow->addWidget(password, 1);
    secretRow->addWidget(eye);
    login->addWidget(labelled(form, "Username", user), 1);
    auto secretBox = labelled(form, "Password", secret);
    secretBox->findChild<QLabel *>()->setBuddy(password);
    login->addWidget(secretBox, 1);
    column->addLayout(login);
    connect(eye, &QPushButton::clicked, this, [this] {
        const bool hidden = password->echoMode() == QLineEdit::Password;
        password->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
        const QString action = hidden ? "Hide password" : "Show password";
        eye->setIcon(icon(hidden ? Symbol::Hidden : Symbol::Eye));
        eye->setToolTip(action);
        eye->setAccessibleName(action);
    });
    tls = new Check("Encrypt the connection (TLS)", form);
    verify = new Check("Check that the broker's certificate is trusted", form);
    column->addWidget(tls);
    column->addWidget(verify);
    auto more = new Disclosure(form, "More options");
    makeOptions(more->body());
    column->addWidget(more);
}
void Setup::makeOptions(QWidget *body) {
    auto column = stack(body, 0, 16);
    auto route = new QHBoxLayout;
    route->setSpacing(12);
    protocol = new Choice(body, "Connection type", {"Standard MQTT", "MQTT over WebSocket"});
    path = input(body, "WebSocket path", "ws");
    pathBox = labelled(body, "WebSocket path", path);
    route->addWidget(labelled(body, "Connection type", protocol), 1);
    route->addWidget(pathBox, 1);
    column->addLayout(route);

    auto follow = new QWidget(body);
    auto topics = stack(follow, 0, 6);
    topics->addWidget(label(follow, "Topics to follow"));
    auto help = label(follow,
                      "# follows everything and $SYS/# adds information about the broker. "
                      "Use + for any one level, as in home/+/power.",
                      "caption");
    help->setWordWrap(true);
    topics->addWidget(help);
    subscriptions = new QListWidget(follow);
    subscriptions->setAccessibleName("Topics to follow");
    subscriptions->setSelectionMode(QAbstractItemView::NoSelection);
    subscriptions->setFocusPolicy(Qt::NoFocus);
    topics->addWidget(subscriptions);
    auto line = new QHBoxLayout;
    filter = input(follow, "Topic to add", "home/+/power");
    auto plus = button(follow, "Add");
    line->addWidget(filter, 1);
    line->addWidget(plus);
    topics->addLayout(line);
    column->addWidget(follow);
    connect(plus, &QPushButton::clicked, this, &Setup::addFilter);
    connect(filter, &QLineEdit::returnPressed, this, &Setup::addFilter);

    clientId = input(body, "Client ID");
    column->addWidget(
        labelled(body, "Client ID", clientId, "Must be different for every device that connects."));

    column->addWidget(label(body, "Certificates", "heading"));
    for (const auto &[key, caption] : QList<QPair<QString, QString>>{
             {"ca", "Certificate authority"}, {"cert", "Client certificate"}, {"key", "Client key"}}) {
        auto edit = input(body, caption, "Not used");
        edit->setReadOnly(true);
        files[key] = edit;
        auto choose = button(body, "Choose…"), clear = button(body, "Clear", "quiet");
        choose->setAccessibleName("Choose " + caption.toLower());
        clear->setAccessibleName("Clear " + caption.toLower());
        auto group = new QWidget(body);
        auto cells = stack<QHBoxLayout>(group, 0, 6);
        cells->addWidget(edit, 1);
        cells->addWidget(choose);
        cells->addWidget(clear);
        column->addWidget(labelled(body, caption, group));
        connect(choose, &QPushButton::clicked, this, [this, edit, caption] {
            const auto file = QFileDialog::getOpenFileName(this, caption);
            if (file.isEmpty())
                return;
            const auto size = QFileInfo(file).size();
            if (size < 128 || size > 16384) {
                showProblem("That does not look like a certificate file. Choose a PEM file of up to 16 KB.");
                return;
            }
            edit->setText(file);
        });
        connect(clear, &QPushButton::clicked, edit, &QLineEdit::clear);
        connect(edit, &QLineEdit::textChanged, this, &Setup::updateProfile);
    }
}
void Setup::showProblem(const QString &text) {
    problem->setText(text);
    problem->setVisible(!text.isEmpty());
}
void Setup::focusName() {
    if (form->isVisibleTo(this))
        host->setFocus();
    else
        connectButton->setFocus();
}
void Setup::load() {
    if (!isolated) {
        const auto raw = QSettings().value("profiles").toByteArray();
        if (raw.size() <= 4 * 1024 * 1024)
            for (auto v : QJsonDocument::fromJson(raw).array())
                if (v.isObject() && profiles.size() < 256)
                    profiles.append(Profile::load(v.toObject()));
    }
    if (profiles.isEmpty()) {
        Profile sample;
        sample.name = "Example";
        sample.demo = true;
        Profile local;
        local.name = "This computer";
        local.host = "localhost";
        profiles = {sample, local};
    }
    for (int i = 0; i < profiles.size(); ++i) {
        list->addItem("");
        refresh(i);
    }
    list->setCurrentRow(0);
}
void Setup::persist() {
    if (isolated) {
        emit notify("Preview mode, changes are temporary");
        return;
    }
    bool sessionOnly = false;
    for (auto &p : profiles) {
        if (!canStoreSecrets) {
            p.stored = false;
            sessionOnly |= !p.password.isEmpty();
        } else if (editedPasswords.contains(p.id)) {
            if (!saveSecret(p.id, p.password)) {
                showProblem("The password could not be saved in Keychain, so nothing was saved. Try again.");
                return;
            }
            p.stored = !p.password.isEmpty();
            editedPasswords.remove(p.id);
        }
    }
    if (!write()) {
        showProblem("The connections could not be saved. Check that this disk is not full.");
        return;
    }
    QSettings settings;
    for (const auto &id : std::as_const(forgotten)) {
        settings.remove("charts/" + id);
        if (!saveSecret(id, {})) {
            showProblem("The deleted connection's password is still in Keychain. Remove it there by hand.");
            return;
        }
    }
    forgotten.clear();
    changes = false;
    unsaved->setText("Changes not saved");
    unsaved->hide();
    showProblem({});
    emit notify(sessionOnly ? "Connections saved. Passwords are kept until you quit." : "Connections saved");
}
bool Setup::write() const {
    QJsonArray rows;
    for (const auto &p : profiles)
        rows.append(p.json());
    QSettings settings;
    settings.setValue("profiles", QJsonDocument(rows).toJson(QJsonDocument::Compact));
    settings.sync();
    return settings.status() == QSettings::NoError;
}
bool Setup::remember() {
    if (isolated)
        return true;
    if (!write())
        return false;
    // A typed password is stored only when Save is pressed.
    changes = canStoreSecrets && !editedPasswords.isEmpty();
    unsaved->setText("Password not saved");
    unsaved->setVisible(changes);
    return true;
}
void Setup::refresh(int row) {
    if (row < 0 || row >= profiles.size() || row >= list->count())
        return;
    const auto &p = profiles.at(row);
    const auto where = p.demo             ? QString("Made-up data, no broker needed")
                       : p.host.isEmpty() ? QString("No address yet")
                                          : p.host;
    list->item(row)->setText((p.name.isEmpty() ? QString("Unnamed") : p.name) + "\n" + where);
    if (row == list->currentRow() && !working) {
        connectButton->setText(startText());
        heading->setText(p.demo             ? QString("Try the example")
                         : p.name.isEmpty() ? QString("New connection")
                                            : p.name);
    }
}
QString Setup::startText() const {
    return profiles.value(list->currentRow()).demo ? "Open the example" : "Connect";
}
void Setup::select(int row) {
    if (row < 0 || row >= profiles.size())
        return;
    loading = true;
    showProblem({});
    auto &p = profiles[row];
    if (p.stored && p.password.isEmpty() && !isolated && !editedPasswords.contains(p.id)) {
        if (auto secret = loadSecret(p.id))
            p.password = *secret;
        else
            showProblem("The saved password could not be read. Type it again to connect.");
    }
    example->setVisible(p.demo);
    form->setVisible(!p.demo);
    save->setVisible(!p.demo);
    unsaved->setVisible(!p.demo && changes);
    // The example has little to read, so its button follows the text instead of the window's edge.
    outer->setStretch(0, p.demo ? 0 : 1);
    outer->setStretch(2, p.demo ? 1 : 0);
    scroll->updateGeometry();
    name->setText(p.name);
    host->setText(p.host);
    port->setText(p.port);
    protocol->setCurrentIndex(p.ws ? 1 : 0);
    path->setText(p.path);
    pathBox->setVisible(p.ws);
    user->setText(p.username);
    password->setText(p.password);
    if (password->echoMode() == QLineEdit::Normal)
        eye->click();
    verify->setChecked(p.validate);
    verify->setVisible(p.tls);
    tls->setChecked(p.tls);
    clientId->setText(p.client);
    files.value("ca")->setText(p.ca);
    files.value("cert")->setText(p.cert);
    files.value("key")->setText(p.key);
    filter->clear();
    showFilters();
    refresh(row);
    scroll->verticalScrollBar()->setValue(0);
    loading = false;
}
void Setup::updateProfile() {
    const auto i = list->currentRow();
    if (loading || i < 0 || i >= profiles.size() || profiles.at(i).demo)
        return;
    Profile &p = profiles[i];
    p.name = name->text();
    p.client = clientId->text();
    p.host = host->text().trimmed();
    p.username = user->text();
    if (p.password != password->text())
        editedPasswords.insert(p.id);
    p.password = password->text();
    p.ws = protocol->currentIndex() == 1;
    p.path = path->text();
    p.validate = verify->isChecked();
    // Switching encryption moves between the usual ports, but never replaces a custom one.
    if (p.tls != tls->isChecked() && port->text() == (p.tls ? "8883" : "1883")) {
        const QSignalBlocker block(port);
        port->setText(p.tls ? "1883" : "8883");
    }
    p.tls = tls->isChecked();
    p.port = port->text();
    pathBox->setVisible(p.ws);
    verify->setVisible(p.tls);
    p.ca = files.value("ca")->text();
    p.cert = files.value("cert")->text();
    p.key = files.value("key")->text();
    changes = true;
    unsaved->setText("Changes not saved");
    unsaved->show();
    refresh(i);
}
void Setup::busy(bool on) {
    working = on;
    for (QWidget *w : QList<QWidget *>{list, add, form, save, remove})
        w->setEnabled(!on);
    connectButton->setText(on ? "Cancel" : startText());
    if (on)
        heading->setText("Connecting to " + profiles.value(list->currentRow()).name + "…");
    else
        refresh(list->currentRow());
}
void Setup::toggle() {
    if (working) {
        emit cancel();
        return;
    }
    const auto i = list->currentRow();
    if (i < 0 || i >= profiles.size())
        return;
    const auto p = profiles.at(i);
    if (auto error = p.problem()) {
        showProblem(*error);
        return;
    }
    showProblem({});
    busy(true);
    emit launch(p);
}
void Setup::create() {
    if (profiles.size() >= 256) {
        showProblem("You can keep up to 256 connections. Delete one first.");
        return;
    }
    Profile fresh;
    fresh.name.clear();
    profiles.append(fresh);
    list->addItem("");
    list->setCurrentRow(list->count() - 1);
    name->setFocus();
}
void Setup::erase() {
    const int i = list->currentRow();
    if (i < 0 || i >= profiles.size())
        return;
    QMessageBox question(QMessageBox::NoIcon, "Delete connection",
                         QString("Delete “%1”?").arg(profiles.at(i).name), QMessageBox::Cancel, this);
    question.setInformativeText("Its settings, dashboard and saved password are removed from this computer.");
    auto confirm = question.addButton("Delete", QMessageBox::DestructiveRole);
    question.setDefaultButton(QMessageBox::Cancel);
    question.exec();
    if (question.clickedButton() != confirm)
        return;
    forgotten.insert(profiles.at(i).id);
    editedPasswords.remove(profiles.at(i).id);
    profiles.removeAt(i);
    {
        const QSignalBlocker block(list);
        delete list->takeItem(i);
        list->setCurrentRow(-1);
    }
    if (profiles.isEmpty())
        create();
    else
        list->setCurrentRow(std::min(i, int(profiles.size()) - 1));
    persist();
}
void Setup::addFilter() {
    const int i = list->currentRow();
    if (i < 0 || i >= profiles.size())
        return;
    auto &filters = profiles[i].filters;
    const auto text = filter->text().trimmed();
    if (!validFilter(text) || filters.size() >= 256) {
        showProblem("Use + for one whole level, and # only at the end.");
        return;
    }
    showProblem({});
    if (!filters.contains(text)) {
        filters.append(text);
        changes = true;
        unsaved->setText("Changes not saved");
        unsaved->show();
    }
    filter->clear();
    showFilters();
}
void Setup::showFilters() {
    subscriptions->clear();
    const int row = list->currentRow();
    if (row < 0 || row >= profiles.size())
        return;
    const auto &filters = profiles.at(row).filters;
    for (const auto &text : filters) {
        auto item = new QListWidgetItem(subscriptions);
        auto line = new QWidget(subscriptions);
        auto cells = stack<QHBoxLayout>(line);
        cells->addWidget(label(line, text), 1);
        auto clear = iconButton(line, Symbol::Close, "Stop following " + text);
        cells->addWidget(clear);
        item->setSizeHint({0, 36});
        subscriptions->setItemWidget(item, line);
        connect(clear, &QPushButton::clicked, this, [this, text, row] {
            if (row >= profiles.size() || list->currentRow() != row)
                return;
            profiles[row].filters.removeAll(text);
            changes = true;
            unsaved->setText("Changes not saved");
            unsaved->show();
            // The clicked button belongs to the list being rebuilt.
            QTimer::singleShot(0, this, &Setup::showFilters);
        });
    }
    subscriptions->setFixedHeight(std::clamp(int(filters.size()), 1, 5) * 36 + 4);
}
void Setup::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && working)
        emit cancel();
    else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !filter->hasFocus())
        toggle();
    else
        QWidget::keyPressEvent(event);
}
