#include "command.h"

namespace {
QString shortText(QString text, int size = 60) {
    text = text.simplified();
    return text.size() > size ? text.left(size) + "…" : text;
}
class SuggestionPainter final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override {
        return {200, option.fontMetrics.height() + 14};
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const auto &t = theme();
        if (option.state & QStyle::State_Selected)
            p->fillRect(option.rect, t.selected);
        const auto r = option.rect.adjusted(12, 0, -12, 0);
        const auto note = index.data(Qt::UserRole).toString();
        p->setFont(option.font);
        const int noteWidth = std::min(p->fontMetrics().horizontalAdvance(note) + 4, r.width() / 2);
        p->setPen(t.muted);
        p->drawText(r, Qt::AlignRight | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(note, Qt::ElideRight, noteWidth));
        p->setPen(t.ink);
        p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideMiddle,
                                                r.width() - noteWidth - 16));
    }
};
} // namespace

CommandBar::CommandBar(QWidget *parent, Source from) : QWidget(parent), source(std::move(from)) {
    setObjectName("command");
    setAttribute(Qt::WA_StyledBackground);
    auto column = stack(this, 0, 4);
    column->setContentsMargins(20, 10, 20, 10);
    auto row = new QHBoxLayout;
    row->setSpacing(10);
    column->addLayout(row);
    auto title = label(this, "Send", "heading");
    row->addWidget(title, 0, Qt::AlignTop);
    title->setContentsMargins(0, 7, 0, 0);
    line = new QPlainTextEdit(this);
    line->setAccessibleName("Command");
    line->setPlaceholderText("Type a topic, then a message. For example: workshop/lights/bench ON");
    line->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    line->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    line->setTabChangesFocus(true);
    line->document()->setDocumentMargin(1);
    line->installEventFilter(this);
    title->setBuddy(line);
    row->addWidget(line, 1);
    tidy = button(this, "Tidy JSON", "quiet");
    tidy->setToolTip("Spread the JSON over several lines so it is easier to check");
    tidy->hide();
    row->addWidget(tidy, 0, Qt::AlignTop);
    send = button(this, "Send", "primary");
    send->setIcon(icon(Symbol::Send, true));
    row->addWidget(send, 0, Qt::AlignTop);
    hint = label(this, {}, "caption");
    hint->setAccessibleName("What will be sent");
    hint->setWordWrap(true);
    hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    column->addWidget(hint);

    popup = new QFrame(window());
    popup->setObjectName("suggestions");
    popup->hide();
    auto popupLayout = stack(popup, 4);
    list = new QListWidget(popup);
    list->setAccessibleName("Suggestions");
    list->setFocusPolicy(Qt::NoFocus);
    list->setItemDelegate(new SuggestionPainter(list));
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    popupLayout->addWidget(list);

    connect(line, &QPlainTextEdit::textChanged, this, &CommandBar::changed);
    connect(send, &QPushButton::clicked, this, &CommandBar::submit);
    connect(list, &QListWidget::itemClicked, this,
            [this](QListWidgetItem *item) { accept(list->row(item)); });
    connect(tidy, &QPushButton::clicked, this, [this] {
        const auto text = line->toPlainText();
        const auto command = parseCommand(text);
        replace(text.left(command.wordStart) + pretty(command.message.toUtf8()));
        line->setFocus();
    });
    changed();
}
CommandBar::~CommandBar() {
    delete popup;
}
void CommandBar::setOnline(bool on) {
    online = on;
    explain();
}
void CommandBar::reset() {
    sent.clear();
    recalled = -1;
    line->clear();
    popup->hide();
}
void CommandBar::focus() {
    line->setFocus();
    suggest();
}
void CommandBar::compose(const QString &topic) {
    replace(quotedTopic(topic) + " ");
    focus();
}
void CommandBar::replace(const QString &text) {
    line->setPlainText(text);
    line->moveCursor(QTextCursor::End);
    // The text changed before the cursor reached its end, so look again from there.
    if (line->hasFocus())
        suggest();
}
void CommandBar::confirm(const QString &text) {
    hint->setText(text);
    hint->setStyleSheet("color:" + theme().good.name());
}
void CommandBar::changed() {
    const int rows = std::clamp(line->document()->lineCount(), 1, 8);
    line->setVerticalScrollBarPolicy(line->document()->lineCount() > rows ? Qt::ScrollBarAsNeeded
                                                                          : Qt::ScrollBarAlwaysOff);
    line->setFixedHeight(rows * line->fontMetrics().lineSpacing() + 18);
    if (!inserting)
        chosen = false;
    explain();
    if (line->hasFocus())
        suggest();
}
void CommandBar::explain() {
    const auto command = parseCommand(line->toPlainText());
    const auto problem = command.problem();
    const auto bytes = command.message.toUtf8();
    const bool looksLikeJson = command.message.startsWith('{') || command.message.startsWith('[');
    const bool json = looksLikeJson && structured(bytes);
    tidy->setVisible(json);
    send->setEnabled(online && !problem);
    hint->setStyleSheet({});
    if (!online) {
        hint->setText("Connect to a broker to send messages.");
        return;
    }
    if (problem) {
        hint->setText(command.topic.isEmpty() ? "Tab completes, Up brings back earlier commands." : *problem);
        return;
    }
    QString text = command.empty ? "Sends an empty message" : "Sends “" + shortText(command.message) + "”";
    text += " to " + command.topic;
    if (command.retain)
        text += command.empty ? " and clears its stored value" : " and stores it as the latest value";
    text += ".";
    if (command.qos)
        text += command.qos == 1 ? " The broker confirms it." : " Delivered exactly once.";
    if (const auto now = source.value(command.topic))
        text += " Now: " + shortText(*now, 40) + ".";
    else {
        text = "This topic has not been seen before, so check its spelling. " + text;
        hint->setStyleSheet("color:" + theme().warning.name());
    }
    static const QRegularExpression lateOption(R"(\s(--(?:retain|confirm|once|empty))\s*\z)");
    if (const auto late = lateOption.match(command.message); late.hasMatch()) {
        text = "To use " + late.captured(1) + ", put it before the message. " + text;
        hint->setStyleSheet("color:" + theme().warning.name());
    }
    if (looksLikeJson && !json) {
        text = "This is not valid JSON yet. " + text;
        hint->setStyleSheet("color:" + theme().warning.name());
    }
    hint->setText(text);
}
void CommandBar::suggest() {
    list->clear();
    const auto text = line->toPlainText();
    const auto command = parseCommand(text);
    QList<Suggestion> found;
    if (online && line->textCursor().atEnd()) {
        if (!command.hasTopic) {
            for (const auto &topic : source.topics(command.topic, 8))
                found.append({quotedTopic(topic.path) + " ", topic.path, shortText(topic.value, 40)});
        } else if (!command.message.contains('\n')) {
            const auto now = source.value(command.topic);
            if (!command.empty)
                for (const auto &message : source.messages(command.topic))
                    if (found.size() < 6 && message != command.message &&
                        message.startsWith(command.message, Qt::CaseInsensitive))
                        found.append({message, shortText(message), now == message ? "now" : "used before"});
            const QList<Suggestion> options{{"--retain ", "--retain", "store as the topic's latest value"},
                                            {"--confirm ", "--confirm", "ask the broker to confirm (QoS 1)"},
                                            {"--once ", "--once", "deliver exactly once (QoS 2)"},
                                            {"--empty ", "--empty", "send an empty message"}};
            // Options would only distract once the message has begun.
            if (command.message.isEmpty() || command.message.startsWith("--"))
                for (const auto &option : options)
                    if (option.title.startsWith(command.message) && !text.contains(option.title + " "))
                        found.append(option);
        }
    }
    if (found.isEmpty()) {
        popup->hide();
        return;
    }
    for (const auto &entry : std::as_const(found)) {
        auto item = new QListWidgetItem(entry.title, list);
        item->setData(Qt::UserRole, entry.note);
        item->setData(Qt::UserRole + 1, entry.insert);
    }
    // Enter completes a topic, but sends a message as typed, so only a topic starts out selected.
    list->setCurrentRow(command.hasTopic ? -1 : 0);
    const int height = int(found.size()) * list->sizeHintForRow(0) + 10;
    const auto corner = line->mapTo(window(), QPoint(0, 0));
    popup->setGeometry(corner.x(), corner.y() - height - 4, std::min(620, line->width()), height);
    popup->show();
    popup->raise();
}
void CommandBar::accept(int row) {
    auto item = list->item(row);
    if (!item)
        return;
    const auto insert = item->data(Qt::UserRole + 1).toString();
    const auto text = line->toPlainText();
    // Changing the text rebuilds the list, so the item must not be used after this.
    replace(text.left(parseCommand(text).wordStart) + insert);
    line->setFocus();
}
void CommandBar::submit() {
    const auto text = line->toPlainText();
    const auto command = parseCommand(text);
    if (!online || command.problem()) {
        explain();
        return;
    }
    sent.removeAll(text);
    sent.append(text);
    while (sent.size() > 50)
        sent.removeFirst();
    recalled = -1;
    // Keep the topic, because the next command is usually for the same device.
    replace(quotedTopic(command.topic) + " ");
    popup->hide();
    emit sendRequested(command);
}
void CommandBar::recall(int step) {
    if (sent.isEmpty())
        return;
    if (recalled < 0)
        recalled = sent.size();
    recalled = std::clamp<qsizetype>(recalled + step, 0, sent.size());
    inserting = true;
    replace(recalled < sent.size() ? sent.at(recalled) : QString());
    inserting = false;
    popup->hide();
}
bool CommandBar::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::FocusOut)
        popup->hide();
    if (event->type() != QEvent::KeyPress)
        return QWidget::eventFilter(watched, event);
    auto key = static_cast<QKeyEvent *>(event);
    const bool open = popup->isVisible();
    const bool single = line->document()->lineCount() == 1;
    switch (key->key()) {
    case Qt::Key_Tab:
        if (!open)
            break;
        accept(std::max(0, list->currentRow()));
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (key->modifiers() & Qt::ShiftModifier)
            break;
        // Enter sends what is written, unless the arrow keys were used to pick a suggestion.
        if (open && (chosen || !parseCommand(line->toPlainText()).hasTopic))
            accept(list->currentRow());
        else
            submit();
        return true;
    case Qt::Key_Down:
    case Qt::Key_Up: {
        const int step = key->key() == Qt::Key_Down ? 1 : -1;
        if (open && !(step < 0 && list->currentRow() <= 0 && !chosen)) {
            list->setCurrentRow((list->currentRow() + step + list->count()) % list->count());
            chosen = true;
            return true;
        }
        if (!single && recalled < 0)
            break;
        recall(step);
        return true;
    }
    case Qt::Key_Escape:
        if (open)
            popup->hide();
        else
            line->clear();
        return true;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}
