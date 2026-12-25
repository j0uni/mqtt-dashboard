#include "window.h"
#include <algorithm>

namespace {
class Branch final : public QTreeWidgetItem {
  public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem &other) const override {
        const auto name = data(0, Part).toString(), otherName = other.data(0, Part).toString();
        // Information about the broker itself stays below the user's own topics.
        if (!parent() && name.startsWith('$') != otherName.startsWith('$'))
            return otherName.startsWith('$');
        const int order = treeWidget()->property("order").toInt();
        if (order == 0)
            return QString::localeAwareCompare(name, otherName) < 0;
        if (order >= 2) {
            const int role = order == 2 ? Messages : Topics;
            const auto a = data(0, role).toULongLong(), b = other.data(0, role).toULongLong();
            if (a != b)
                return a > b;
        }
        return data(0, Arrival).toULongLong() < other.data(0, Arrival).toULongLong();
    }
};
bool shouldOpen(const QTreeWidgetItem *group, int preference) {
    // Broker statistics are many and rarely what someone came for.
    return !group->data(0, Path).toString().startsWith('$') &&
           group->childCount() <= expandLimits.value(preference);
}
} // namespace

void Window::begin(Profile p) {
    active = p;
    active.password.clear();
    client->start(std::move(p));
}
void Window::online() {
    trouble.clear();
    if (live) {
        updateStatus();
        updateBanner();
        showStatus("Connected again");
        return;
    }
    live = true;
    log.append(QTime::currentTime().toString("HH:mm:ss  ") + "Connected to " + active.uri());
    connectionName->setText(active.name.isEmpty() ? active.host : active.name);
    view->clear("Waiting for messages", "Following " + active.filters.join(", ") +
                                            ". Values appear here as soon as a device sends something.");
    if (!isolated)
        dashboard->loadProfile(active.id);
    pages->setCurrentIndex(1);
    disconnectAction->setEnabled(true);
    showPlace(dashboard->count() ? 1 : 0);
    tree->setFocus();
    updateStatus();
    updateBanner();
    changed = true;
    filterChanged = true;
    if (!setup->remember())
        showStatus("This connection could not be saved. Check that this disk is not full.");
}
void Window::lost(const QString &why, bool retrying) {
    log.append(QTime::currentTime().toString("HH:mm:ss  ") + why);
    if (!retrying) {
        setup->busy(false);
        setup->showProblem("Could not connect. " + why);
        return;
    }
    toClear.clear();
    deletion->stop();
    trouble = "The connection was lost. " + why + (why.endsWith('.') ? "" : ".") +
              " Trying again. The values shown may be out of date.";
    updateStatus();
    updateBanner();
}
void Window::reset() {
    live = false;
    client->stop();
    deletion->stop();
    toClear.clear();
    active = Profile{};
    toast->hide();
    trouble.clear();
    buffered.clear();
    pausedBytes = 0;
    overflow = paused = false;
    used = 0;
    sequence = 0;
    nodes.clear();
    dirty.clear();
    {
        const QSignalBlocker block(tree);
        tree->clear();
        tree->release();
    }
    {
        const QSignalBlocker block(search);
        search->clear();
    }
    selected.reset();
    dashboard->clear();
    command->reset();
    view->clear({}, {});
    hold->setText("Pause");
    holdAction->setText("Pause");
    disconnectAction->setEnabled(false);
    updateBanner();
    pages->setCurrentIndex(0);
    setup->busy(false);
    setup->focusName();
}
void Window::receive(Message m) {
    if (!live)
        return;
    const auto full = [this] { return pausedBytes >= pauseCapacity || buffered.size() >= 250000; };
    if (!paused && full())
        flushIncoming();
    if (full()) {
        overflow = true;
        return;
    }
    m.number = sequence++;
    pausedBytes += m.bufferCost();
    buffered.push_back(std::move(m));
}
void Window::pause() {
    if (!live)
        return;
    paused = !paused;
    hold->setText(paused ? "Resume" : "Pause");
    holdAction->setText(paused ? "Resume" : "Pause");
    flushIncoming();
    updateBanner();
}
void Window::renderNode(Node &node) {
    auto item = node.item;
    const auto name = item->data(0, Part).toString();
    item->setText(NameColumn, name.isEmpty()                      ? QString("(no name)")
                              : name == "$SYS" && !item->parent() ? QString("Broker information")
                                                                  : name);
    item->setText(ValueColumn,
                  node.active() ? oneLineText(node.history.messages.last().payload)
                  : item->isExpanded()
                      ? QString()
                      : QString("%1 %2").arg(node.topics).arg(node.topics == 1 ? "topic" : "topics"));
    item->setToolTip(NameColumn, Qt::convertFromPlainText(item->data(0, Path).toString()));
    item->setData(0, Received, node.active() ? node.history.messages.last().time : 0);
    const bool stored = node.active() && node.history.messages.last().retained;
    item->setData(0, Stored, stored);
    item->setToolTip(AgeColumn, stored ? storedHelp : QString());
    item->setData(0, Topics, node.topics);
    item->setData(0, Messages, node.total);
    if (std::exchange(node.flashPending, false))
        item->setData(0, FlashUntil, QVariant::fromValue(QDeadlineTimer(topicFlashMs, Qt::PreciseTimer)));
}
void Window::flushIncoming() {
    if (!live)
        return;
    const auto place = tree->place();
    if (!paused) {
        overflow = false;
        for (int i = 0; i < 800 && !buffered.empty(); ++i) {
            auto m = std::move(buffered.front());
            buffered.pop_front();
            pausedBytes -= m.bufferCost();
            apply(m);
        }
        if (!buffered.empty())
            QTimer::singleShot(0, this, &Window::flushIncoming);
    } else
        updateBanner();
    redraw();
    if (!place)
        return;
    if (const auto node = nodes.constFind(place->path); node != nodes.cend())
        tree->restore(node->item, place->y);
}
void Window::redraw() {
    if (!live || (dirty.isEmpty() && !filterChanged && !changed))
        return;
    tree->setUpdatesEnabled(false);
    const auto work = std::exchange(dirty, {});
    for (const auto &key : work) {
        auto n = nodes.find(key);
        if (n != nodes.end())
            renderNode(*n);
    }
    if (filterChanged || (changed && !search->text().isEmpty()))
        filter();
    if (changed) {
        sort();
        if (!selected || std::any_of(work.cbegin(), work.cend(), [this](const QString &key) {
                return key == *selected || key.startsWith(*selected + '/');
            }))
            updateDetail();
        dashboard->refresh();
    }
    tree->setUpdatesEnabled(true);
    if (search->text().isEmpty()) {
        int count = 0;
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
            count += tree->topLevelItem(i)->data(0, Topics).toInt();
        found->setText(count == 0 ? QString("No topics yet")
                                  : QString("%1 %2").arg(count).arg(count == 1 ? "topic" : "topics"));
    }
    changed = false;
    filterChanged = false;
}
void Window::autoExpand(Node &node, bool open) {
    if (node.manualExpansion || node.item->isExpanded() == open)
        return;
    // Closing a group would move the topic someone is looking at, or hide it.
    if (!open && selected && !filterChanged)
        return;
    // Keep an automatic change distinct from a group the user opened or closed.
    const QSignalBlocker block(tree);
    node.item->setExpanded(open);
    renderNode(node);
}
void Window::filter() {
    const auto query = search->text().trimmed();
    QSet<QTreeWidgetItem *> visible;
    int count = 0;
    if (!query.isEmpty())
        for (auto it = nodes.cbegin(); it != nodes.cend(); ++it) {
            if (!it->active() || (!it.key().contains(query, Qt::CaseInsensitive) &&
                                  !it->history.messages.last().text().contains(query, Qt::CaseInsensitive)))
                continue;
            ++count;
            for (auto item = it->item; item && !visible.contains(item); item = item->parent())
                visible.insert(item);
        }
    for (auto &node : nodes) {
        const auto item = node.item;
        item->setHidden(!query.isEmpty() && !visible.contains(item));
        if (filterChanged)
            node.manualExpansion = false;
        if (item->childCount() && (filterChanged || !query.isEmpty()))
            autoExpand(node, query.isEmpty() ? shouldOpen(item, preferences.expand) : count <= 200);
    }
    if (!query.isEmpty())
        found->setText(count == 0 ? QString("Nothing matches. Try a shorter word.")
                                  : QString("%1 %2").arg(count).arg(count == 1 ? "match" : "matches"));
}
void Window::sort(bool everything) {
    // Message and topic counts change all the time. While a topic is picked, the rows keep their
    // order and new ones go last.
    if (!everything && selected && preferences.order >= 2)
        return;
    const auto place = tree->place();
    tree->setProperty("order", preferences.order);
    tree->sortItems(0, Qt::AscendingOrder);
    if (!place)
        return;
    if (const auto node = nodes.constFind(place->path); node != nodes.cend())
        tree->restore(node->item, place->y);
}
void Window::selection() {
    const auto current = tree->currentItem();
    selected = current ? std::optional(current->data(0, Path).toString()) : std::nullopt;
    updateDetail();
}
void Window::openTopic(const QString &path) {
    const auto node = nodes.constFind(path);
    if (node == nodes.cend()) {
        showStatus("This topic has not sent anything yet");
        return;
    }
    showPlace(0);
    if (node->item->isHidden())
        search->clear();
    for (auto parent = node->item->parent(); parent; parent = parent->parent())
        parent->setExpanded(true);
    tree->setCurrentItem(node->item);
    tree->scrollToItem(node->item);
}
void Window::updateDetail() {
    const auto it = selected ? nodes.constFind(*selected) : nodes.cend();
    if (it == nodes.cend()) {
        if (!nodes.isEmpty())
            view->clear("Choose a topic",
                        "Its current value, recent changes and earlier messages appear here.");
        return;
    }
    TopicState state;
    state.path = *selected;
    state.messages = it->history.messages;
    state.own = it->own;
    state.total = it->total;
    state.topics = it->topics;
    // QMap keeps a group's topics together, right after the group itself.
    const auto prefix = *selected + '/';
    for (auto child = nodes.lowerBound(prefix);
         child != nodes.cend() && child.key().startsWith(prefix) && state.children.size() < 200; ++child)
        if (child->active()) {
            const auto &m = child->history.messages.last();
            state.children.append(
                {child.key(),
                 prefix.startsWith("$SYS/") ? brokerStatistic(m.payload) : oneLineText(m.payload), m.time,
                 m.retained});
        }
    view->show(std::move(state));
    updatePin();
}
void Window::updatePin() {
    view->setPinned(dashboard->contains(view->topic(), view->field()));
}
void Window::pinField(const QString &topic, const QString &field) {
    const auto node = nodes.constFind(topic);
    if (node == nodes.cend())
        return;
    switch (dashboard->pin(topic, field, node->history)) {
    case Dashboard::PinResult::Added:
        showStatus("Pinned to dashboard");
        break;
    case Dashboard::PinResult::Duplicate:
        showPlace(1);
        break;
    case Dashboard::PinResult::Full:
        showStatus("The dashboard holds 32 cards. Remove one first.");
        break;
    }
}
CommandBar::Source Window::commandSource() {
    return {[this](const QString &typed, int limit) {
                QList<CommandBar::Topic> starts, contains;
                for (auto it = nodes.cbegin(); it != nodes.cend() && starts.size() < limit; ++it) {
                    if (!it->active() || it.key().startsWith('$'))
                        continue;
                    if (it.key().startsWith(typed, Qt::CaseInsensitive))
                        starts.append({it.key(), oneLineText(it->history.messages.last().payload)});
                    else if (contains.size() < limit && it.key().contains(typed, Qt::CaseInsensitive))
                        contains.append({it.key(), oneLineText(it->history.messages.last().payload)});
                }
                return (starts + contains).mid(0, limit);
            },
            [this](const QString &topic) -> std::optional<QString> {
                const auto it = nodes.constFind(topic);
                if (it == nodes.cend() || !it->active())
                    return {};
                return it->history.messages.last().text();
            },
            [this](const QString &topic) {
                // The value it had before comes first, since switching back is the usual command.
                QStringList seen;
                const auto it = nodes.constFind(topic);
                if (it != nodes.cend() && it->active()) {
                    const auto &list = it->history.messages;
                    const auto now = list.last().payload;
                    for (auto m = list.crbegin(); m != list.crend() && seen.size() < 20; ++m)
                        if (m->payload != now && !m->payload.isEmpty() && m->payload.size() <= 2000 &&
                            !seen.contains(m->text()))
                            seen.append(m->text());
                    if (now.size() <= 2000)
                        seen.append(QString::fromUtf8(now));
                }
                return seen;
            }};
}
void Window::send(const Command &request) {
    if (!client->publish(request.topic, request.message.toUtf8(), request.qos, request.retain)) {
        showStatus("The message could not be sent. Check the connection and try again.");
        return;
    }
    command->confirm(QString("%1 to %2%3")
                         .arg(request.qos && !active.demo ? "Sent, waiting for confirmation," : "Sent",
                              request.topic, active.demo ? " in the example" : ""));
}
void Window::erase(bool recursive) {
    if (!selected || !client->online() || deletion->isActive())
        return;
    QStringList names;
    // Visit each active topic once, in arrival order even when the view is sorted.
    const auto visit = [this, recursive, &names](auto &&self, const QString &pathKey) -> void {
        const auto node = nodes.constFind(pathKey);
        if (node == nodes.cend())
            return;
        if (node->active())
            names << pathKey;
        if (!recursive || names.size() >= 50)
            return;
        QList<QTreeWidgetItem *> children;
        for (int i = 0; i < node->item->childCount(); ++i)
            children << node->item->child(i);
        std::sort(children.begin(), children.end(), [](const auto *a, const auto *b) {
            return a->data(0, Arrival).toULongLong() < b->data(0, Arrival).toULongLong();
        });
        for (const auto *child : std::as_const(children)) {
            self(self, child->data(0, Path).toString());
            if (names.size() >= 50)
                break;
        }
    };
    visit(visit, *selected);
    if (names.isEmpty()) {
        showStatus("There is no value to clear here");
        return;
    }
    QMessageBox box(QMessageBox::NoIcon, "Clear stored values",
                    names.size() == 1
                        ? "Clear the stored value of " + names.first() + "?"
                        : QString("Clear %1 stored values in %2?").arg(names.size()).arg(*selected),
                    QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(
        "The broker forgets the last value it keeps for each topic. Everyone who uses this broker "
        "is affected. A device can still send a new value later." +
        QString(names.size() == 50 ? " At most 50 topics are cleared at a time." : ""));
    if (names.size() > 1)
        box.setDetailedText(names.join('\n'));
    auto confirm = box.addButton("Clear", QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != confirm || !client->online())
        return;
    toClear = names;
    deletion->start(20);
    nextDeletion();
}
void Window::nextDeletion() {
    if (!toClear.isEmpty() && !client->publish(toClear.takeFirst(), {}, 0, true)) {
        toClear.clear();
        deletion->stop();
        showStatus("Clearing stopped because the connection was lost");
        return;
    }
    if (toClear.isEmpty()) {
        deletion->stop();
        showStatus("Stored values cleared");
    }
}
void Window::apply(const Message &m) {
    if (!live || m.topic.isEmpty())
        return;
    const auto prior = nodes.constFind(m.topic);
    // The topic's older entries can make room for its newest reading.
    constexpr qsizetype historyLimit = 192 * 1024 * 1024;
    const auto available = historyLimit - used + (prior != nodes.cend() ? prior->history.bytes : 0);
    if (m.topic.size() > 4096 || m.topic.count('/') >= 128 || m.size() > available) {
        showStatus("A message is too large to show, or its topic name is too long.");
        return;
    }
    const auto parts = m.topic.split('/');
    QTreeWidgetItem *parent = nullptr;
    QString key;
    const bool newValue = preferences.highlight && !m.payload.isEmpty() &&
                          (prior == nodes.cend() || !prior->active() ||
                           prior->history.messages.constLast().payload != m.payload);
    const int delta = int(!m.payload.isEmpty()) - int(prior != nodes.cend() && prior->active());
    if (prior == nodes.cend() && nodes.size() + parts.size() > 50000) {
        showStatus("There are more than 50,000 topics. Follow fewer topics to see the new ones.");
        return;
    }
    for (qsizetype i = 0; i < parts.size(); ++i) {
        if (i)
            key += '/';
        key += parts.at(i);
        auto it = nodes.find(key);
        if (it == nodes.end()) {
            auto item = parent ? new Branch(parent) : new Branch(tree);
            item->setData(0, Path, key);
            item->setData(0, Part, parts.at(i));
            item->setData(0, Arrival, m.number);
            it = nodes.insert(key, Node{item, {}});
            if (parent && search->text().isEmpty()) {
                auto branch = nodes.find(parent->data(0, Path).toString());
                if (branch != nodes.end())
                    autoExpand(*branch, shouldOpen(parent, preferences.expand));
            }
        }
        it->topics += delta;
        it->total++;
        // A collapsed branch represents changes hidden below it. A topic with its own value
        // only flashes for changes to that value.
        if (newValue && (i + 1 == parts.size() || (!it->active() && !it->item->isExpanded())))
            it->flashPending = true;
        dirty.insert(key);
        parent = it->item;
        if (i + 1 == parts.size()) {
            ++it->own;
            used -= it->history.bytes;
            it->history.append(m);
            while (it->history.bytes > available)
                it->history.bytes -= it->history.messages.takeFirst().size();
            used += it->history.bytes;
        }
    }
    changed = true;
    dashboard->append(m);
    if (m.payload.isEmpty())
        pruneEmptyLeaf(parent);
}
void Window::pruneEmptyLeaf(QTreeWidgetItem *item) {
    // Only the highest removed subtree contributes to the surviving ancestors' adjustment.
    quint64 removed = 0;
    while (item && item->childCount() == 0) {
        const auto key = item->data(0, Path).toString();
        auto it = nodes.find(key);
        if (it == nodes.end() || it->active())
            break;
        if (tree->currentItem() == item)
            tree->setCurrentItem(nullptr);
        auto parent = item->parent();
        used -= it->history.bytes;
        removed = it->total;
        dirty.remove(key);
        nodes.erase(it);
        const auto discarded = std::unique_ptr<QTreeWidgetItem>(
            parent ? parent->takeChild(parent->indexOfChild(item))
                   : tree->takeTopLevelItem(tree->indexOfTopLevelItem(item)));
        item = parent;
    }
    for (auto ancestor = item; removed && ancestor; ancestor = ancestor->parent()) {
        auto it = nodes.find(ancestor->data(0, Path).toString());
        if (it != nodes.end())
            it->total -= removed;
    }
}
