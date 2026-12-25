#include "window.h"
#include <algorithm>

namespace {
// Fades a highlight behind a new value and writes how old the value is.
class TopicDelegate final : public QStyledItemDelegate {
  public:
    explicit TopicDelegate(QTreeWidget *tree) : QStyledItemDelegate(tree), nextFrame(new QTimer(this)) {
        nextFrame->setSingleShot(true);
        connect(nextFrame, &QTimer::timeout, tree->viewport(), qOverload<>(&QWidget::update));
    }
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        const auto received = index.siblingAtColumn(NameColumn).data(Received).toLongLong();
        if (index.column() == ValueColumn)
            option->font = withTabularDigits(option->font);
        if (index.column() == AgeColumn) {
            option->text = !received ? QString()
                           : index.siblingAtColumn(NameColumn).data(Stored).toBool()
                               ? storedText
                               : ageText(QDateTime::currentMSecsSinceEpoch() - received);
            option->displayAlignment = Qt::AlignRight | Qt::AlignVCenter;
            option->features |= QStyleOptionViewItem::HasDisplay;
        }
        if (index.column() == AgeColumn || (index.column() == ValueColumn && !received))
            for (auto role : {QPalette::Text, QPalette::HighlightedText})
                option->palette.setColor(role, theme().muted);
    }
    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override {
        const auto remaining =
            index.column() == ValueColumn
                ? index.siblingAtColumn(NameColumn).data(FlashUntil).value<QDeadlineTimer>().remainingTime()
                : 0;
        // An open group has no text of its own, so only its topics light up.
        if (remaining > 0 && !index.data().toString().isEmpty()) {
            auto color = theme().fresh;
            color.setAlphaF(std::min(1.F, float(remaining) / (topicFlashMs * 0.6F)));
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawRoundedRect(option.rect.adjusted(0, 2, -4, -2), 4, 4);
            painter->restore();
            // Only visible highlights ask for another frame, sharing one timer.
            if (!nextFrame->isActive())
                nextFrame->start(32);
        }
        QStyledItemDelegate::paint(painter, option, index);
    }

  private:
    QTimer *nextFrame;
};
const QStringList appearances{"Same as this computer", "Light", "Dark"};
const QStringList orders{"Name", "First seen", "Most messages", "Most topics"};
} // namespace

TopicTree::TopicTree(QWidget *parent) : QTreeWidget(parent) {
    setVerticalScrollMode(ScrollPerPixel);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (!measuring)
            reach = std::min(reach, value);
    });
}
std::optional<TopicTree::Place> TopicTree::place() const {
    const auto at = [this](const QTreeWidgetItem *item) {
        return Place{item->data(0, Path).toString(), visualItemRect(item).top()};
    };
    if (const auto picked = currentItem()) {
        const auto row = visualItemRect(picked);
        if (row.isValid() && row.intersects(viewport()->rect()))
            return at(picked);
    }
    // At the top with nothing picked, new topics may simply appear.
    const auto first = verticalScrollBar()->value() > 0 ? itemAt(1, 1) : nullptr;
    return first ? std::optional(at(first)) : std::nullopt;
}
void TopicTree::restore(QTreeWidgetItem *item, int y) {
    executeDelayedItemsLayout();
    const auto row = visualItemRect(item);
    if (!row.isValid() || row.top() == y)
        return;
    auto bar = verticalScrollBar();
    const int target = std::max(0, bar->value() + row.top() - y);
    reach = target;
    updateGeometries();
    bar->setValue(target);
}
void TopicTree::resizeEvent(QResizeEvent *event) {
    // A taller list would otherwise pull its last rows down.
    if (currentItem())
        reach = std::max(reach, verticalScrollBar()->value());
    QTreeWidget::resizeEvent(event);
}
void TopicTree::updateGeometries() {
    auto bar = verticalScrollBar();
    const QScopedValueRollback guard(measuring, true);
    const int before = bar->value();
    QTreeWidget::updateGeometries();
    if (reach > bar->maximum()) {
        bar->setMaximum(reach);
        bar->setValue(std::min(before, reach));
    }
}

Window::Window(bool preview) : isolated(preview) {
    setWindowTitle("MQTT Dashboard");
    setMinimumSize(900, 600);
    resize(1180, 780);
    loadPreferences();
    client = new Client(this);
    notification = new QTimer(this);
    notification->setSingleShot(true);
    refresh = new QTimer(this);
    clock = new QTimer(this);
    deletion = new QTimer(this);

    pages = new QStackedWidget(this);
    setCentralWidget(pages);
    setup = new Setup(pages, isolated);
    pages->addWidget(setup);
    auto main = new QWidget(pages);
    main->setObjectName("page");
    main->setAttribute(Qt::WA_StyledBackground);
    pages->addWidget(main);
    auto column = stack(main);
    column->addWidget(makeTopBar(main));
    banner = new QFrame(main);
    banner->setObjectName("banner");
    auto notice = stack<QHBoxLayout>(banner, 0, 12);
    notice->setContentsMargins(20, 8, 20, 8);
    bannerText = label(banner, {});
    bannerText->setWordWrap(true);
    notice->addWidget(bannerText, 1);
    bannerButton = button(banner, "Resume");
    notice->addWidget(bannerButton);
    places = new QStackedWidget(main);
    column->addWidget(places, 1);
    // Below the page, so that nothing being read moves when it comes and goes.
    column->addWidget(banner);
    auto split = new QSplitter(Qt::Horizontal, places);
    split->addWidget(makeSidebar(split));
    view = new TopicView(split);
    split->addWidget(view);
    split->setHandleWidth(1);
    split->setChildrenCollapsible(false);
    split->setSizes({460, 720});
    split->setStretchFactor(1, 1);
    places->addWidget(split);
    dashboard = new Dashboard(places);
    places->addWidget(dashboard);
    command = new CommandBar(main, commandSource());
    column->addWidget(command);
    toast = label(main, {}, "toast");
    toast->hide();
    makeMenu();

    connect(setup, &Setup::launch, this, &Window::begin);
    connect(setup, &Setup::notify, this, &Window::showStatus);
    connect(setup, &Setup::cancel, this, &Window::reset);
    connect(client, &Client::ready, this, &Window::online);
    connect(client, &Client::received, this, &Window::receive);
    connect(client, &Client::failed, this, &Window::lost);
    connect(client, &Client::notice, this, [this](const QString &text) {
        if (live)
            command->confirm(text);
        showStatus(text);
    });
    connect(notification, &QTimer::timeout, toast, &QWidget::hide);
    connect(refresh, &QTimer::timeout, this, &Window::flushIncoming);
    refresh->start(300);
    // Ages move on even when no messages arrive.
    connect(clock, &QTimer::timeout, this, [this] {
        if (!live)
            return;
        tree->viewport()->update();
        view->tick();
        dashboard->refresh();
    });
    clock->start(1000);
    connect(deletion, &QTimer::timeout, this, &Window::nextDeletion);
    connect(bannerButton, &QPushButton::clicked, this, &Window::pause);
    connect(view, &TopicView::composeRequested, command, &CommandBar::compose);
    connect(view, &TopicView::openRequested, this, &Window::openTopic);
    connect(view, &TopicView::pinRequested, this, &Window::pinField);
    connect(view, &TopicView::clearRequested, this, &Window::erase);
    connect(view, &TopicView::copied, this, &Window::showStatus);
    connect(view, &TopicView::fieldChanged, this, &Window::updatePin);
    connect(dashboard, &Dashboard::openRequested, this, &Window::openTopic);
    connect(dashboard, &Dashboard::exploreRequested, this, [this] { showPlace(0); });
    connect(dashboard, &Dashboard::changed, this, [this] {
        const auto count = dashboard->count();
        dashboardTab->setText(count ? QString("Dashboard (%1)").arg(count) : QString("Dashboard"));
        updatePin();
    });
    connect(command, &CommandBar::sendRequested, this, &Window::send);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Window::applyPreferences);
    applyPreferences();
    reset();
}
Window::~Window() {
    disconnect(QGuiApplication::styleHints(), nullptr, this, nullptr);
    client->stop();
}
QWidget *Window::makeTopBar(QWidget *parent) {
    auto bar = new QWidget(parent);
    bar->setObjectName("topbar");
    bar->setAttribute(Qt::WA_StyledBackground);
    bar->setFixedHeight(56);
    auto row = stack<QHBoxLayout>(bar, 0, 8);
    row->setContentsMargins(20, 0, 14, 0);
    auto names = new QVBoxLayout;
    names->setSpacing(0);
    names->addStretch();
    connectionName = label(bar, {}, "heading");
    status = label(bar, {}, "state");
    names->addWidget(connectionName);
    names->addWidget(status);
    names->addStretch();
    row->addLayout(names, 1);
    topicsTab = button(bar, "Topics", "tab");
    dashboardTab = button(bar, "Dashboard", "tab");
    auto tabs = new QButtonGroup(bar);
    for (auto tab : {topicsTab, dashboardTab}) {
        tab->setCheckable(true);
        tab->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        tabs->addButton(tab);
        row->addWidget(tab);
    }
    topicsTab->setChecked(true);
    connect(topicsTab, &QPushButton::clicked, this, [this] { showPlace(0); });
    connect(dashboardTab, &QPushButton::clicked, this, [this] { showPlace(1); });
    auto right = new QHBoxLayout;
    right->addStretch();
    hold = button(bar, "Pause", "quiet");
    hold->setToolTip("Stop the screen from changing while you read. Messages are kept.");
    right->addWidget(hold);
    auto settings = iconButton(bar, Symbol::Settings, "Settings");
    right->addWidget(settings);
    auto leave = button(bar, "Disconnect", "quiet");
    right->addWidget(leave);
    row->addLayout(right, 1);
    connect(hold, &QPushButton::clicked, this, &Window::pause);
    connect(settings, &QPushButton::clicked, this, &Window::showSettings);
    connect(leave, &QPushButton::clicked, this, &Window::reset);
    return bar;
}
QWidget *Window::makeSidebar(QWidget *parent) {
    auto side = new QWidget(parent);
    side->setObjectName("sidebar");
    side->setAttribute(Qt::WA_StyledBackground);
    side->setMinimumWidth(300);
    auto column = stack(side, 12, 8);
    column->setContentsMargins(12, 14, 12, 8);
    search = input(side, "Search", "Search topics and values");
    search->setObjectName("search");
    search->setClearButtonEnabled(true);
    search->addAction(icon(Symbol::Search), QLineEdit::LeadingPosition);
    search->installEventFilter(this);
    column->addWidget(search);
    tree = new TopicTree(side);
    tree->setObjectName("topics");
    tree->setAccessibleName("Topics");
    tree->setHeaderLabels({"Topic", "Value", "Updated"});
    tree->setItemDelegate(new TopicDelegate(tree));
    tree->setMouseTracking(true);
    tree->setUniformRowHeights(true);
    tree->setAllColumnsShowFocus(true);
    tree->setIndentation(18);
    tree->setExpandsOnDoubleClick(false);
    tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    tree->installEventFilter(this);
    auto header = tree->header();
    header->setStretchLastSection(false);
    header->setSectionsMovable(false);
    header->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(ValueColumn, QHeaderView::Interactive);
    header->setSectionResizeMode(AgeColumn, QHeaderView::Fixed);
    header->resizeSection(ValueColumn, 150);
    header->resizeSection(AgeColumn, 66);
    tree->headerItem()->setTextAlignment(AgeColumn, Qt::AlignRight | Qt::AlignVCenter);
    column->addWidget(tree, 1);
    found = label(side, {}, "caption");
    found->setContentsMargins(4, 0, 0, 0);
    column->addWidget(found);

    connect(search, &QLineEdit::textChanged, this, [this] {
        filterChanged = true;
        redraw();
    });
    connect(tree, &QTreeWidget::currentItemChanged, this, &Window::selection);
    connect(tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        // A group without a value opens with one click. A topic with a value is read first.
        const auto node = nodes.constFind(item->data(0, Path).toString());
        if (item->childCount() && node != nodes.cend() && !node->active())
            item->setExpanded(!item->isExpanded());
    });
    connect(tree, &QTreeWidget::itemEntered, this, [this](QTreeWidgetItem *item) {
        if (preferences.hover)
            tree->setCurrentItem(item);
    });
    const auto expansionChanged = [this](QTreeWidgetItem *item) {
        auto node = nodes.find(item->data(0, Path).toString());
        if (node != nodes.end()) {
            node->manualExpansion = true;
            dirty.insert(node.key());
        }
    };
    connect(tree, &QTreeWidget::itemExpanded, this, expansionChanged);
    connect(tree, &QTreeWidget::itemCollapsed, this, expansionChanged);
    connect(tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &position) {
        const auto item = tree->itemAt(position);
        if (!item)
            return;
        tree->setCurrentItem(item);
        const auto topic = item->data(0, Path).toString();
        const auto node = nodes.constFind(topic);
        if (node == nodes.cend())
            return;
        auto menu = new QMenu(tree);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        if (node->active())
            for (const auto &leaf : leaves(node->history.messages.last().payload)) {
                if (menu->actions().size() >= 12)
                    continue;
                auto name =
                    leaf.path.isEmpty() ? QString("Pin to dashboard") : "Pin " + leaf.path + " to dashboard";
                menu->addAction(icon(Symbol::Pin), name.replace("&", "&&"), this,
                                [this, topic, field = leaf.path] { pinField(topic, field); });
            }
        if (!topic.startsWith('$'))
            menu->addAction(icon(Symbol::Send), "Send to this topic", this,
                            [this, topic] { command->compose(topic); });
        menu->addAction(icon(Symbol::Copy), "Copy topic", this, [this, topic] {
            QApplication::clipboard()->setText(topic);
            showStatus("Topic copied");
        });
        menu->popup(tree->viewport()->mapToGlobal(position));
    });
    return side;
}
void Window::makeMenu() {
    auto app = menuBar()->addMenu("Connection");
    auto about = app->addAction("About MQTT Dashboard", this, [this] {
        QMessageBox::about(this, "MQTT Dashboard", "See what your MQTT devices report, and how it changes.");
    });
    about->setMenuRole(QAction::AboutRole);
    auto settings = app->addAction("Settings…", QKeySequence::Preferences, this, &Window::showSettings);
    settings->setMenuRole(QAction::PreferencesRole);
    app->addAction("Connection log…", this, [this] {
        QMessageBox box(QMessageBox::NoIcon, "Connection log", live ? active.uri() : "Not connected",
                        QMessageBox::Close, this);
        box.setTextFormat(Qt::PlainText);
        box.setInformativeText(log.isEmpty() ? QString("Nothing has happened yet.")
                                             : log.mid(std::max<qsizetype>(0, log.size() - 15)).join('\n'));
        box.exec();
    });
    disconnectAction = app->addAction("Disconnect", this, &Window::reset);
    app->addSeparator();
    app->addAction("Quit", QKeySequence::Quit, this, &QWidget::close)->setMenuRole(QAction::QuitRole);

    auto edit = menuBar()->addMenu("Edit");
    for (const auto &[key, name] :
         QList<QPair<QKeySequence::StandardKey, QString>>{{QKeySequence::Undo, "Undo"},
                                                          {QKeySequence::Redo, "Redo"},
                                                          {QKeySequence::Cut, "Cut"},
                                                          {QKeySequence::Copy, "Copy"},
                                                          {QKeySequence::Paste, "Paste"},
                                                          {QKeySequence::SelectAll, "Select All"}})
        edit->addAction(name, QKeySequence(key), this, [key] {
            if (auto w = QApplication::focusWidget()) {
                const auto k = QKeySequence(key)[0];
                QKeyEvent press(QEvent::KeyPress, k.key(), k.keyboardModifiers());
                QApplication::sendEvent(w, &press);
            }
        });
    edit->addSeparator();
    edit->addAction("Find", QKeySequence::Find, this, [this] {
        if (!live)
            return;
        showPlace(0);
        search->setFocus();
        search->selectAll();
    });
    edit->addAction("Send a Command", QKeySequence("Ctrl+K"), this, [this] {
        if (live)
            command->focus();
    });

    auto show = menuBar()->addMenu("View");
    show->addAction("Topics", QKeySequence("Ctrl+1"), this, [this] { showPlace(0); });
    show->addAction("Dashboard", QKeySequence("Ctrl+2"), this, [this] { showPlace(1); });
    holdAction = show->addAction("Pause", QKeySequence("Ctrl+Shift+P"), this, &Window::pause);
    show->addSeparator();
    const auto scale = [this](double to) {
        preferences.scale = std::clamp(to, 0.8, 2.0);
        savePreferences();
        applyPreferences();
        showStatus(QString("Text size %1%").arg(qRound(preferences.scale * 100)));
    };
    auto larger = show->addAction("Larger Text", this, [this, scale] { scale(preferences.scale + 0.1); });
    larger->setShortcuts({QKeySequence("Ctrl++"), QKeySequence("Ctrl+=")});
    show->addAction("Smaller Text", QKeySequence("Ctrl+-"), this,
                    [this, scale] { scale(preferences.scale - 0.1); });
    show->addAction("Normal Text Size", QKeySequence("Ctrl+0"), this, [scale] { scale(1); });
}
void Window::loadPreferences() {
    if (isolated)
        return;
    const auto map = QSettings().value("display").toMap();
    preferences.appearance = std::clamp(map.value("appearance", 0).toInt(), 0, 2);
    preferences.expand = std::clamp(map.value("expand", 2).toInt(), 0, int(expandLimits.size()) - 1);
    preferences.order = std::clamp(map.value("order", 0).toInt(), 0, int(orders.size()) - 1);
    preferences.highlight = map.value("highlight", true).toBool();
    preferences.hover = map.value("hover", false).toBool();
    preferences.scale = std::clamp(map.value("scale", 1.0).toDouble(), 0.8, 2.0);
    preferences.locale = map.value("locale").toString();
}
void Window::savePreferences() {
    if (!isolated)
        QSettings().setValue("display", QVariantMap{{"appearance", preferences.appearance},
                                                    {"expand", preferences.expand},
                                                    {"order", preferences.order},
                                                    {"highlight", preferences.highlight},
                                                    {"hover", preferences.hover},
                                                    {"scale", preferences.scale},
                                                    {"locale", preferences.locale}});
}
void Window::applyPreferences() {
    // Title bars and file dialogs follow the chosen appearance too.
    const auto wanted = preferences.appearance == 0   ? Qt::ColorScheme::Unknown
                        : preferences.appearance == 1 ? Qt::ColorScheme::Light
                                                      : Qt::ColorScheme::Dark;
    if (!isolated && std::exchange(requestedScheme, wanted) != wanted)
        QGuiApplication::styleHints()->setColorScheme(wanted);
    const auto system = QGuiApplication::styleHints()->colorScheme();
    setTheme(preferences.appearance == 2 || (preferences.appearance == 0 && system == Qt::ColorScheme::Dark));
    setPalette(themePalette());
    setStyleSheet(themeSheet(preferences.scale));
    const auto region = preferences.locale.isEmpty() ? QLocale::system() : QLocale(preferences.locale);
    view->setLocale(region);
    dashboard->setLocale(region);
    view->refreshTheme();
    updateStatus();
    sort(true);
    placeToast();
}
void Window::showSettings() {
    QDialog dialog(this);
    dialog.setWindowTitle("Settings");
    dialog.setMinimumWidth(420);
    auto column = stack(&dialog, 24, 16);
    auto look = new Choice(&dialog, "Appearance", appearances);
    look->setCurrentIndex(preferences.appearance);
    column->addWidget(labelled(&dialog, "Appearance", look));
    auto order = new Choice(&dialog, "Sort topics by", orders);
    order->setCurrentIndex(preferences.order);
    column->addWidget(labelled(&dialog, "Sort topics by", order));
    auto open = new Choice(&dialog, "Open groups automatically",
                           {"Never", "Up to 5 topics", "Up to 15 topics", "Up to 30 topics", "Always"});
    open->setCurrentIndex(preferences.expand);
    column->addWidget(labelled(&dialog, "Open groups automatically", open));
    auto region = new Choice(&dialog, "Date and number format");
    region->addItem("Same as this computer", QString());
    QMap<QString, QString> names;
    for (const auto &l :
         QLocale::matchingLocales(QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory))
        names.insert(QLocale::languageToString(l.language()) + " (" +
                         QLocale::territoryToString(l.territory()) + ")",
                     l.name());
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        region->addItem(it.key(), it.value());
    region->setCurrentIndex(std::max(0, region->findData(preferences.locale)));
    column->addWidget(labelled(&dialog, "Date and number format", region));
    auto highlight = new Check("Highlight values when they change", &dialog);
    highlight->setChecked(preferences.highlight);
    column->addWidget(highlight);
    auto hover = new Check("Show a topic when the pointer moves over it", &dialog);
    hover->setChecked(preferences.hover);
    column->addWidget(hover);
    auto done = button(&dialog, "Done", "primary");
    done->setDefault(true);
    column->addWidget(done, 0, Qt::AlignRight);
    connect(done, &QPushButton::clicked, &dialog, &QDialog::accept);
    // Changes show at once, so there is nothing to apply or lose.
    const auto update = [&] {
        const bool reopen = preferences.expand != open->currentIndex();
        preferences.appearance = look->currentIndex();
        preferences.order = order->currentIndex();
        preferences.expand = open->currentIndex();
        preferences.locale = region->currentData().toString();
        preferences.highlight = highlight->isChecked();
        preferences.hover = hover->isChecked();
        savePreferences();
        applyPreferences();
        if (reopen) {
            filterChanged = true;
            redraw();
        }
    };
    for (auto choice : {look, order, open, region})
        connect(choice, &QComboBox::currentIndexChanged, &dialog, update);
    for (auto box : {highlight, hover})
        connect(box, &QCheckBox::toggled, &dialog, update);
    dialog.exec();
}
void Window::showPlace(int index) {
    if (!live)
        return;
    places->setCurrentIndex(index);
    (index == 0 ? topicsTab : dashboardTab)->setChecked(true);
    if (index == 1)
        dashboard->refresh();
}
void Window::updateStatus() {
    const auto &t = theme();
    const bool connected = live && client->online();
    status->setText(connected ? "● Connected" : "○ Trying to reconnect");
    status->setStyleSheet("color:" + (connected ? t.good : t.warning).name());
    command->setOnline(connected);
}
void Window::updateBanner() {
    QString text;
    if (!trouble.isEmpty())
        text = trouble;
    else if (overflow)
        text = "Too many messages are waiting, so new ones are being skipped. Resume to catch up.";
    else if (paused)
        text = buffered.empty() ? QString("Paused. New messages will wait here.")
                                : QString("Paused. %1 new %2 waiting.")
                                      .arg(buffered.size())
                                      .arg(buffered.size() == 1 ? "message is" : "messages are");
    if (paused && !text.isEmpty() && double(pausedBytes) / pauseCapacity > 0.5 && !overflow)
        text += QString(" The buffer is %1% full.").arg(qRound(double(pausedBytes) / pauseCapacity * 100));
    bannerText->setText(text);
    bannerButton->setVisible(paused);
    banner->setVisible(!text.isEmpty());
    // The short message sits above the bar, once the layout has made room for it.
    QTimer::singleShot(0, this, &Window::placeToast);
}
void Window::showStatus(const QString &message) {
    log.append(QTime::currentTime().toString("HH:mm:ss  ") + message.left(300));
    while (log.size() > 100)
        log.removeFirst();
    auto host = pages->currentWidget();
    if (toast->parentWidget() != host)
        toast->setParent(host);
    toast->setText(toast->fontMetrics().elidedText(message, Qt::ElideRight, width() - 120));
    toast->show();
    toast->raise();
    placeToast();
    notification->start(2500);
}
void Window::placeToast() {
    toast->adjustSize();
    toast->move((width() - toast->width()) / 2,
                pages->height() - toast->height() -
                    (live ? command->height() + (banner->isVisible() ? banner->height() : 0) + 14 : 80));
}
void Window::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    placeToast();
}
bool Window::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent *>(event);
        if (watched == search && key->key() == Qt::Key_Escape) {
            search->clear();
            tree->setFocus();
            return true;
        }
        if (watched == search && key->key() == Qt::Key_Down) {
            tree->setFocus();
            return true;
        }
        if (watched == tree) {
            if (key->key() == Qt::Key_Escape) {
                // Letting go of the topic lets the list sort itself again.
                tree->setCurrentItem(nullptr);
                sort(true);
                return true;
            }
            if (key->key() == Qt::Key_Delete || key->key() == Qt::Key_Backspace) {
                erase(true);
                return true;
            }
            if (key->matches(QKeySequence::Copy) && selected) {
                QApplication::clipboard()->setText(*selected);
                showStatus("Topic copied");
                return true;
            }
            if (!key->text().isEmpty() && key->text().front().isPrint() && key->text() != " " &&
                !(key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
                search->setFocus();
                search->insert(key->text());
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
void Window::capture(QString pathName) {
    picture = std::move(pathName);
    QTimer::singleShot(500, this, &Window::snapshot);
}
void Window::snapshot() {
    QApplication::exit(grab().save(picture, "PNG") ? EXIT_SUCCESS : EXIT_FAILURE);
}
