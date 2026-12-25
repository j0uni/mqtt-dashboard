#include "topic_view.h"

namespace {
QTreeWidget *table(QWidget *parent, const QString &name, const QStringList &columns) {
    auto t = new QTreeWidget(parent);
    t->setObjectName("table");
    t->setAccessibleName(name);
    t->setHeaderLabels(columns);
    t->setRootIsDecorated(false);
    t->setUniformRowHeights(true);
    t->setTextElideMode(Qt::ElideRight);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    t->header()->setSectionsMovable(false);
    t->header()->setStretchLastSection(true);
    t->setFont(withTabularDigits(t->font()));
    return t;
}
// A table inside a scrolling page is as tall as its rows, up to a limit.
void fit(QTreeWidget *t, int rows) {
    const int row = std::max(t->sizeHintForRow(0), t->fontMetrics().height() + 11);
    t->setFixedHeight(t->header()->sizeHint().height() + row * std::clamp(t->topLevelItemCount(), 1, rows) +
                      4);
}
QString oneLine(const QString &text, int size = 300) {
    return text.left(size).simplified();
}
QString changeText(double now, double before) {
    const double by = now - before;
    if (by == 0)
        return "no change";
    return (by > 0 ? "up " : "down ") + readingText(QString::number(std::abs(by), 'g', 6).toDouble());
}
QString sizeText(qsizetype bytes) {
    return bytes < 1024 ? QString("%1 bytes").arg(bytes)
                        : QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}
// Wrapping a very long text would freeze the window, so only its beginning is shown.
constexpr qsizetype shownLimit = 64 * 1024;
QString beginning(const QString &whole) {
    return whole.size() <= shownLimit
               ? whole
               : whole.left(shownLimit) +
                     "\n\n… Only the beginning is shown. Copy latest message copies it all.";
}
} // namespace

TopicView::TopicView(QWidget *parent) : QScrollArea(parent) {
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto content = new QWidget(this);
    content->setObjectName("content");
    auto outer = stack(content);
    pages = new QStackedWidget(content);
    outer->addWidget(pages);
    setWidget(content);

    auto nothing = new QWidget(pages);
    auto middle = stack(nothing, 24, 8);
    middle->addStretch();
    emptyTitle = label(nothing, {}, "title");
    emptyText = label(nothing, {}, "muted");
    for (auto l : {emptyTitle, emptyText}) {
        l->setAlignment(Qt::AlignCenter);
        l->setWordWrap(true);
        middle->addWidget(l);
    }
    middle->addStretch();
    pages->addWidget(nothing);

    page = new QWidget(pages);
    auto column = stack(page, 24, 0);
    parents = label(page, {}, "caption");
    parents->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    column->addWidget(parents);
    auto top = new QHBoxLayout;
    top->setSpacing(6);
    column->addLayout(top);
    title = label(page, {}, "title");
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    top->addWidget(title, 1);
    compose = button(page, "Send to this topic");
    compose->setIcon(icon(Symbol::Send));
    top->addWidget(compose);
    auto more = iconButton(page, Symbol::More, "More actions for this topic");
    top->addWidget(more);
    auto menu = new QMenu(more);
    more->setMenu(menu);
    menu->addAction(icon(Symbol::Copy), "Copy topic", this, [this] {
        QApplication::clipboard()->setText(state.path);
        emit copied("Topic copied");
    });
    copyValue = menu->addAction(icon(Symbol::Copy), "Copy latest message", this, [this] {
        if (state.messages.isEmpty())
            return;
        QApplication::clipboard()->setText(state.messages.last().text());
        emit copied("Message copied");
    });
    menu->addSeparator();
    clearOne = menu->addAction("Clear stored value…", this, [this] { emit clearRequested(false); });
    clearGroup = menu->addAction("Clear all stored values in this group…", this,
                                 [this] { emit clearRequested(true); });
    column->addSpacing(12);
    value = label(page, {}, "value");
    value->setFont(withTabularDigits(value->font()));
    value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    value->setWordWrap(true);
    column->addWidget(value);
    auto line = new QHBoxLayout;
    line->setSpacing(16);
    age = label(page, {}, "muted");
    change = label(page, {}, "muted");
    line->addWidget(age);
    line->addWidget(change);
    line->addStretch();
    column->addLayout(line);

    fieldsTitle = label(page, {}, "heading");
    fieldsTitle->setContentsMargins(0, 20, 0, 6);
    column->addWidget(fieldsTitle);
    fields = table(page, "Values", {"Name", "Now", "Before"});
    column->addWidget(fields);

    graphBox = new QWidget(page);
    auto graph = stack(graphBox, 0, 8);
    graph->setContentsMargins(0, 24, 0, 0);
    auto graphTop = new QHBoxLayout;
    graphTitle = label(graphBox, {}, "heading");
    graphTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    graphTop->addWidget(graphTitle, 1);
    pin = button(graphBox, "Pin to dashboard");
    graphTop->addWidget(pin);
    graph->addLayout(graphTop);
    plot = new Plot(graphBox);
    plot->setFixedHeight(180);
    graph->addWidget(plot);
    column->addWidget(graphBox);

    historyBox = new QWidget(page);
    auto past = stack(historyBox, 0, 6);
    past->setContentsMargins(0, 24, 0, 0);
    past->addWidget(label(historyBox, "Earlier messages", "heading"));
    past->addWidget(label(historyBox, "Select one to see what has changed since.", "caption"));
    history = table(historyBox, "Earlier messages", {"Received", "Gap before", "Message"});
    history->setContextMenuPolicy(Qt::ActionsContextMenu);
    past->addWidget(history);
    column->addWidget(historyBox);

    messageBox = new QWidget(page);
    auto message = stack(messageBox, 0, 8);
    message->setContentsMargins(0, 24, 0, 0);
    auto messageTop = new QHBoxLayout;
    messageTitle = label(messageBox, {}, "heading");
    messageTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    messageTop->addWidget(messageTitle, 1);
    mode = new Choice(messageBox, "Show message as", {"Changes", "Easy to read", "As received"});
    messageTop->addWidget(mode);
    message->addLayout(messageTop);
    text = new QTextBrowser(messageBox);
    text->setAccessibleName("Message");
    text->setOpenLinks(false);
    text->setFixedHeight(210);
    message->addWidget(text);
    column->addWidget(messageBox);

    column->addSpacing(16);
    details = new Disclosure(page, "Technical details");
    auto detail = stack(details->body());
    facts = label(details->body(), {}, "muted");
    facts->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detail->addWidget(facts);
    column->addWidget(details);
    column->addStretch();
    pages->addWidget(page);

    connect(compose, &QPushButton::clicked, this, [this] { emit composeRequested(state.path); });
    connect(pin, &QPushButton::clicked, this, [this] { emit pinRequested(state.path, selectedField); });
    connect(mode, &QComboBox::currentIndexChanged, this, &TopicView::showMessage);
    connect(fields, &QTreeWidget::itemSelectionChanged, this, [this] {
        const auto item = fields->currentItem();
        if (!item || !item->isSelected() || !state.children.isEmpty())
            return;
        selectedField = item->data(0, Qt::UserRole).toString();
        showGraph();
        emit fieldChanged();
    });
    connect(fields, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        if (!state.children.isEmpty())
            emit openRequested(item->data(0, Qt::UserRole).toString());
    });
    connect(history, &QTreeWidget::itemClicked, this, &TopicView::compare);
    for (auto t : {fields, history})
        t->installEventFilter(this);
    auto copyRow = history->addAction("Copy this message", QKeySequence::Copy, this, [this] {
        const auto item = history->currentItem();
        for (const auto &m : std::as_const(state.messages))
            if (item && item->data(0, Qt::UserRole).toULongLong() == m.number) {
                QApplication::clipboard()->setText(m.text());
                emit copied("Message copied");
                break;
            }
    });
    copyRow->setShortcutContext(Qt::WidgetShortcut);
}
void TopicView::compare(QTreeWidgetItem *item) {
    const auto number = item->data(0, Qt::UserRole).toULongLong();
    const bool same = compared == number || number == state.messages.last().number;
    compared = same ? std::nullopt : std::optional(number);
    if (same)
        history->clearSelection();
    else
        mode->setCurrentIndex(0);
    showMessage();
}
bool TopicView::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::KeyPress && (watched == fields || watched == history)) {
        const auto key = static_cast<QKeyEvent *>(event)->key();
        auto item = static_cast<QTreeWidget *>(watched)->currentItem();
        if (item && (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space)) {
            // Return and Space do what a click does, on every system.
            if (watched == history)
                compare(item);
            else if (!state.children.isEmpty())
                emit openRequested(item->data(0, Qt::UserRole).toString());
            return true;
        }
    }
    return QScrollArea::eventFilter(watched, event);
}
void TopicView::clear(const QString &heading, const QString &explanation) {
    state = {};
    compared.reset();
    selectedField.clear();
    emptyTitle->setText(heading);
    emptyText->setText(explanation);
    // The hidden page must not make the empty one taller than the window.
    page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    pages->setCurrentIndex(0);
}
void TopicView::show(TopicState next) {
    if (next.path != state.path) {
        compared.reset();
        selectedField.clear();
        verticalScrollBar()->setValue(0);
    }
    state = std::move(next);
    page->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    pages->setCurrentIndex(1);
    auto levels = state.path.split('/');
    const auto name = levels.takeLast();
    title->setText(name.isEmpty() ? "(no name)" : name);
    title->setToolTip(Qt::convertFromPlainText(state.path));
    parents->setText(levels.join("  /  "));
    parents->setVisible(!levels.isEmpty());

    const bool has = !state.messages.isEmpty() && !state.messages.last().payload.isEmpty();
    compose->setVisible(!state.path.startsWith('$') && !state.messages.isEmpty());
    copyValue->setEnabled(has);
    clearOne->setEnabled(has);
    clearGroup->setVisible(!state.children.isEmpty());

    const bool table = has && structured(state.messages.last().payload);
    value->setVisible(has && !table);
    if (has && !table) {
        const auto whole = state.messages.last().text();
        const auto brief = oneLine(whole, 2000);
        const bool large = brief.size() <= 24;
        value->setObjectName(large ? "value" : "heading");
        value->style()->polish(value);
        value->setText(brief.size() > 200 ? brief.left(200) + "…" : brief);
    }
    if (has)
        showFields();
    else
        showChildren();
    if (has && !state.children.isEmpty()) {
        // A topic can hold a value and other topics. The value leads, the tree shows the rest.
        fieldsTitle->setVisible(table);
        fields->setVisible(table);
    }
    historyBox->setVisible(state.messages.size() > 1);
    showGraph();
    showHistory();
    showMessage();
    details->setVisible(!state.messages.isEmpty());
    if (!state.messages.isEmpty()) {
        const auto &m = state.messages.last();
        const QStringList delivery{"0, sent once without confirmation", "1, confirmed, may repeat",
                                   "2, delivered exactly once"};
        facts->setText(QString("Topic: %1\nReceived: %2\nDelivery (QoS): %3\nStored by the broker "
                               "(retained): %4\nSize: %5\nMessages on this topic: %6, of which %7 kept here")
                           .arg(state.path, clockText(m.time, locale()), delivery.value(m.qos),
                                m.retained ? "yes, it may be older than it looks" : "not marked as stored",
                                sizeText(m.payload.size()))
                           .arg(state.own)
                           .arg(state.messages.size()));
    }
    tick();
}
void TopicView::tick() {
    if (pages->currentIndex() == 0)
        return;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    if (state.messages.isEmpty())
        age->setText(QString("%1 %2, %3 %4")
                         .arg(state.topics)
                         .arg(state.topics == 1 ? "topic" : "topics")
                         .arg(state.total)
                         .arg(state.total == 1 ? "message" : "messages"));
    else {
        const auto &latest = state.messages.last();
        const auto since = ageText(now - latest.time);
        age->setText((latest.retained ? "Stored value, received " : "Updated ") +
                     (since == "now" ? "just now" : since + " ago"));
    }
    if (state.messages.isEmpty())
        for (int i = 0; i < fields->topLevelItemCount(); ++i)
            fields->topLevelItem(i)->setText(
                2, state.children.value(i).stored ? storedText : ageText(now - state.children.value(i).time));
}
void TopicView::showFields() {
    const auto now = leaves(state.messages.last().payload);
    QMap<QString, Leaf> before;
    if (state.messages.size() > 1)
        for (const auto &leaf : leaves(state.messages.at(state.messages.size() - 2).payload))
            before.insert(leaf.path, leaf);
    const bool single = now.size() == 1 && now.first().path.isEmpty();
    fieldsTitle->setVisible(!single);
    fields->setVisible(!single);
    change->setVisible(single);
    // The selected field stays selected while it exists, otherwise the first number,
    // or failing that the first state such as ON, is chosen.
    const auto exists = [&now](const QString &path) {
        return std::any_of(now.cbegin(), now.cend(), [&path](const Leaf &l) { return l.path == path; });
    };
    if (!exists(selectedField)) {
        auto first =
            std::find_if(now.cbegin(), now.cend(), [](const Leaf &l) { return l.number && !l.word(); });
        if (first == now.cend())
            first = std::find_if(now.cbegin(), now.cend(), [](const Leaf &l) { return l.number; });
        if (first == now.cend())
            first = now.cbegin();
        selectedField = first == now.cend() ? QString() : first->path;
    }
    if (single) {
        const auto old = before.value({});
        const auto &leaf = now.first();
        if (state.messages.size() < 2)
            change->setText("First message");
        else if (leaf.text == old.text)
            change->setText("Same as the message before");
        else if (leaf.number && old.number)
            change->setText("Before: " + oneLine(old.text, 40) +
                            (leaf.text == readingText(*leaf.number) || leaf.text.toDouble() != 0
                                 ? ", " + changeText(*leaf.number, *old.number)
                                 : QString()));
        else
            change->setText("Before: " + oneLine(old.text, 60));
        return;
    }
    fieldsTitle->setText("Values in the message");
    fields->setHeaderLabels({"Name", "Now", "Before"});
    const QSignalBlocker block(fields);
    while (fields->topLevelItemCount() > now.size())
        delete fields->takeTopLevelItem(fields->topLevelItemCount() - 1);
    for (qsizetype i = 0; i < now.size(); ++i) {
        const auto &leaf = now.at(i);
        auto item = fields->topLevelItem(int(i));
        if (!item)
            item = new QTreeWidgetItem(fields);
        const auto old = before.constFind(leaf.path);
        const bool differs = old != before.cend() && old->text != leaf.text;
        item->setText(0, leaf.path);
        item->setText(1, oneLine(leaf.text));
        item->setText(2, old == before.cend() ? (before.isEmpty() ? QString() : QString("new"))
                         : differs            ? oneLine(old->text)
                                              : QString("same"));
        auto bold = fields->font();
        bold.setBold(differs);
        item->setFont(1, bold);
        item->setForeground(2, theme().muted);
        item->setToolTip(0, leaf.number ? "Select to show its graph" : "Select to pin it to the dashboard");
        item->setData(0, Qt::UserRole, leaf.path);
        if (leaf.path == selectedField)
            fields->setCurrentItem(item);
    }
    fields->setColumnWidth(0, std::max(150, fields->width() * 45 / 100));
    fields->setColumnWidth(1, std::max(90, fields->width() * 27 / 100));
    fit(fields, 14);
}
void TopicView::showChildren() {
    change->hide();
    fieldsTitle->setText(state.topics > state.children.size()
                             ? QString("Current values, first %1").arg(state.children.size())
                             : QString("Current values in this group"));
    fieldsTitle->setVisible(!state.children.isEmpty());
    fields->setVisible(!state.children.isEmpty());
    fields->setHeaderLabels({"Topic", "Value", "Updated"});
    const QSignalBlocker block(fields);
    while (fields->topLevelItemCount() > state.children.size())
        delete fields->takeTopLevelItem(fields->topLevelItemCount() - 1);
    for (qsizetype i = 0; i < state.children.size(); ++i) {
        const auto &child = state.children.at(i);
        auto item = fields->topLevelItem(int(i));
        if (!item)
            item = new QTreeWidgetItem(fields);
        item->setText(0, child.path.mid(state.path.size() + 1));
        item->setText(1, oneLine(child.value));
        item->setFont(1, fields->font());
        item->setForeground(2, theme().muted);
        item->setToolTip(0, "Open this topic");
        item->setData(0, Qt::UserRole, child.path);
    }
    fields->clearSelection();
    fields->setColumnWidth(0, std::max(150, fields->width() * 45 / 100));
    fields->setColumnWidth(1, std::max(90, fields->width() * 35 / 100));
    fit(fields, 20);
}
void TopicView::showGraph() {
    QList<QPointF> points;
    QStringList words;
    bool current = false, drawn = false;
    for (const auto &m : std::as_const(state.messages)) {
        current = drawn = false;
        for (const auto &leaf : leaves(m.payload))
            if (leaf.path == selectedField) {
                current = true;
                if (!leaf.number)
                    continue;
                points.append(QPointF(double(m.time), *leaf.number));
                noteWord(words, *leaf.number, leaf.word() ? leaf.text : QString());
                drawn = true;
            }
    }
    plot->setVisible(drawn);
    graphBox->setVisible(current);
    graphTitle->setText(!drawn ? (selectedField.isEmpty() ? QString("Keep an eye on this value")
                                                          : "Keep an eye on " + selectedField)
                        : selectedField.isEmpty() ? QString("Recent values")
                                                  : "Recent values of " + selectedField);
    plot->show(points, {}, words);
}
void TopicView::showHistory() {
    if (state.messages.size() < 2)
        return;
    const int scroll = history->verticalScrollBar()->value();
    const auto count = state.messages.size();
    while (history->topLevelItemCount() > count)
        delete history->takeTopLevelItem(history->topLevelItemCount() - 1);
    history->clearSelection();
    for (qsizetype i = 0; i < count; ++i) {
        const auto &m = state.messages.at(count - 1 - i);
        auto item = history->topLevelItem(int(i));
        if (!item)
            item = new QTreeWidgetItem(history);
        item->setText(0, clockText(m.time, locale()));
        item->setText(1, i + 1 < count ? durationText(m.time - state.messages.at(count - 2 - i).time)
                                       : QString());
        item->setText(2, m.payload.isEmpty() ? QString("(cleared)") : oneLineText(m.payload));
        item->setForeground(1, theme().muted);
        item->setData(0, Qt::UserRole, m.number);
        if (compared == m.number)
            item->setSelected(true);
    }
    history->setColumnWidth(0, std::max(100, history->width() * 28 / 100));
    history->setColumnWidth(1, std::max(80, history->width() * 17 / 100));
    fit(history, 8);
    history->verticalScrollBar()->setValue(scroll);
}
void TopicView::showMessage() {
    if (state.messages.isEmpty() || state.messages.last().payload.isEmpty()) {
        messageBox->hide();
        return;
    }
    const auto &latest = state.messages.last();
    const Message *other = nullptr;
    if (compared)
        for (const auto &m : std::as_const(state.messages))
            if (m.number == *compared)
                other = &m;
    if (!other)
        compared.reset();
    // A short plain value is already shown in full at the top.
    messageBox->setVisible(other || structured(latest.payload) || latest.payload.size() > 60 ||
                           latest.payload.contains('\n'));
    messageTitle->setText(other && mode->currentIndex() == 0
                              ? "Changes from " + clockText(other->time, locale()) + " to now"
                          : mode->currentIndex() == 0 ? "What changed in the message"
                                                      : "Full message");
    if (!other && state.messages.size() > 1)
        other = &state.messages.at(state.messages.size() - 2);
    const int scroll = text->verticalScrollBar()->value();
    if (mode->currentIndex() == 2)
        text->setPlainText(beginning(latest.text()));
    else if (mode->currentIndex() == 1 || !other || latest.payload.size() > shownLimit ||
             other->payload.size() > shownLimit)
        text->setPlainText(beginning(pretty(latest.payload)));
    else {
        const auto &t = theme();
        QString html;
        for (const auto &line : difference(pretty(other->payload), pretty(latest.payload))) {
            const auto body = line.text.toHtmlEscaped();
            if (line.kind == DiffLine::Same)
                html += "<span style='color:" + t.muted.name() + "'>  " + body + "</span>\n";
            else if (line.kind == DiffLine::Added)
                html += "<span style='color:" + t.good.name() + "'><b>+ " + body + "</b></span>\n";
            else
                html += "<span style='color:" + t.bad.name() + "'>− " + body + "</span>\n";
        }
        text->setHtml("<div style='white-space:pre-wrap'>" + html + "</div>");
    }
    text->verticalScrollBar()->setValue(scroll);
}
void TopicView::setPinned(bool on) {
    pin->setText(on ? "Show on dashboard" : "Pin to dashboard");
    pin->setIcon(icon(on ? Symbol::Check : Symbol::Pin));
}
void TopicView::refreshTheme() {
    auto fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    fixed.setPixelSize(std::max(11, QFontInfo(font()).pixelSize() - 1));
    text->document()->setDefaultFont(fixed);
    if (!state.path.isEmpty())
        show(state);
}
