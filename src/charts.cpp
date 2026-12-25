#include "charts.h"
#include <numbers>

namespace {
const QList<int> intervals{0, 60, 300, 900, 3600, 21600, 86400};
const QStringList intervalNames{
    "Everything collected", "Last minute", "Last 5 minutes", "Last 15 minutes", "Last hour",
    "Last 6 hours",         "Last day"};
const QStringList curves{"Straight lines", "Smooth curve", "Step after each value", "Step before each value",
                         "Averaged curve"};
double tangent(QPointF a, QPointF b, QPointF c) {
    const double left = b.x() - a.x(), right = c.x() - b.x();
    if (left <= 0 || right <= 0)
        return 0;
    const double u = (b.y() - a.y()) / left, v = (c.y() - b.y()) / right;
    if (std::signbit(u) != std::signbit(v))
        return 0;
    const double weighted = (u * right + v * left) / (left + right);
    return std::copysign(std::min({2 * std::abs(u), 2 * std::abs(v), std::abs(weighted)}), u);
}
} // namespace

QString clockText(qint64 time, const QLocale &locale) {
    const auto stamp = QDateTime::fromMSecsSinceEpoch(time);
    auto text = locale.toString(stamp.time(), "HH:mm:ss");
    if (stamp.date() != QDate::currentDate())
        text = locale.toString(stamp.date(), QLocale::ShortFormat) + "  " + text;
    return text;
}

void noteWord(QStringList &words, double value, const QString &word) {
    if (word.isEmpty())
        return;
    if (words.isEmpty())
        words = {QString(), QString()};
    words[value == 1 ? 1 : 0] = word;
}
ChartDomain chartDomain(const QList<QPointF> &points, std::optional<double> low, std::optional<double> high) {
    if (points.isEmpty())
        return {-1, 1};
    const auto [first, last] = std::minmax_element(points.cbegin(), points.cend(),
                                                   [](QPointF a, QPointF b) { return a.y() < b.y(); });
    const double min = first->y(), max = last->y();
    ChartDomain domain{min, max};
    // On/off readings keep a fixed scale, and a constant value sits in the middle.
    if ((min == 0 || min == 1) && (max == 0 || max == 1))
        domain = {0, 1};
    else if (min == max)
        domain = {min - 0.5 * std::abs(min), min + 0.5 * std::abs(min)};
    if (low)
        domain.bottom = *low;
    if (high)
        domain.top = *high;
    return domain;
}

QList<double> chartTicks(ChartDomain domain, double height) {
    const auto [low, high] = std::minmax(domain.bottom, domain.top);
    if (!std::isfinite(low) || !std::isfinite(high))
        return {};
    if (low == high)
        return {low};
    const int count = height >= 700 ? 20 : height > 300 ? 10 : 5;
    const double step = (high - low) / count;
    if (!(step > 0) || !std::isfinite(step))
        return {};
    const double power = std::floor(std::log(step) / std::numbers::ln10);
    const double error = step / std::pow(10., power);
    const int factor = error >= std::sqrt(50.)   ? 10
                       : error >= std::sqrt(10.) ? 5
                       : error >= std::sqrt(2.)  ? 2
                                                 : 1;
    // Like d3-array, use reciprocal increments for fractional steps to avoid accumulated error.
    const bool fractional = power < 0;
    const double stride = fractional ? std::pow(10., -power) / factor : std::pow(10., power) * factor;
    if (!std::isfinite(stride) || stride == 0)
        return {};
    const double first = std::ceil(fractional ? low * stride : low / stride);
    const double last = std::floor(fractional ? high * stride : high / stride);
    if (!std::isfinite(first) || !std::isfinite(last))
        return {};
    QList<double> ticks;
    for (int i = 0; i <= last - first && i < 64; ++i) {
        const double tick = fractional ? (first + i) / stride : (first + i) * stride;
        if (std::isfinite(tick) && (ticks.isEmpty() || ticks.constLast() != tick))
            ticks.append(tick);
    }
    if (domain.top < domain.bottom)
        std::reverse(ticks.begin(), ticks.end());
    return ticks;
}

QPainterPath linePath(const QList<QPointF> &points, int mode) {
    QPainterPath path;
    if (points.isEmpty())
        return path;
    path.moveTo(points.first());
    for (qsizetype i = 1; i < points.size(); ++i) {
        auto a = points.at(i - 1), b = points.at(i);
        if (mode == 1 && points.size() > 2 && b.x() > a.x()) {
            const double width = b.x() - a.x(), dx = width / 3;
            const double slope = (b.y() - a.y()) / width;
            double m0 = i > 1 ? tangent(points.at(i - 2), a, b) : 0;
            const double m1 = i + 1 < points.size() ? tangent(a, b, points.at(i + 1)) : (3 * slope - m0) / 2;
            if (i == 1)
                m0 = (3 * slope - m1) / 2;
            path.cubicTo(a + QPointF(dx, m0 * dx), b - QPointF(dx, m1 * dx), b);
        } else if (mode == 4) {
            if (i == 1)
                path.lineTo((5 * a + b) / 6);
            const auto c = i + 1 < points.size() ? points.at(i + 1) : b;
            path.cubicTo((2 * a + b) / 3, (a + 2 * b) / 3, (a + 4 * b + c) / 6);
            if (i + 1 == points.size())
                path.lineTo(b);
        } else {
            if (mode == 2)
                path.lineTo(b.x(), a.y());
            if (mode == 3)
                path.lineTo(a.x(), b.y());
            path.lineTo(b);
        }
    }
    return path;
}

Plot::Plot(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_Hover);
    setMinimumHeight(130);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}
void Plot::show(const QList<QPointF> &points, std::optional<qint64> from, const QStringList &names) {
    words = names;
    data = points;
    start = from;
    update();
}
bool Plot::event(QEvent *event) {
    if (event->type() == QEvent::HoverMove) {
        cursor = static_cast<QHoverEvent *>(event)->position();
        update();
    } else if (event->type() == QEvent::HoverLeave) {
        cursor.reset();
        update();
    }
    return QWidget::event(event);
}
void Plot::paintEvent(QPaintEvent *) {
    const auto &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    auto small = withTabularDigits(font());
    small.setPixelSize(std::max(11, QFontInfo(font()).pixelSize() - 2));
    p.setFont(small);
    const auto metrics = p.fontMetrics();
    if (data.isEmpty()) {
        p.setPen(t.muted);
        p.drawText(rect(), Qt::AlignCenter, "No values in this period yet");
        return;
    }
    const auto [bottom, top] = chartDomain(data, low, high);
    const double span = top - bottom;
    if (!std::isfinite(span))
        return;
    const double textHeight = metrics.height();
    QRectF area(0, textHeight / 2, width() - 8, height() - 2 * textHeight - 6);
    // A state is either one word or the other, so it moves in steps with nothing in between.
    const bool states = !words.isEmpty() && !low && !high;
    const auto ticks = states ? QList<double>{0, 1} : chartTicks({bottom, top}, area.height());
    const auto name = [&](double value) {
        return states && (value == 0 || value == 1) ? words.value(int(value)) : abbreviatedNumber(value);
    };
    int axis = 0;
    for (const double tick : ticks)
        axis = std::max(axis, metrics.horizontalAdvance(name(tick)));
    area.setLeft(axis + 10);
    if (area.width() < 20 || area.height() < 20)
        return;
    const double first = start ? double(*start) : data.first().x();
    const double last = std::max(data.last().x(), first);
    const auto place = [&](QPointF value) {
        const double x = last == first ? area.center().x()
                                       : area.left() + (value.x() - first) / (last - first) * area.width();
        const double y = span == 0
                             ? area.center().y()
                             : area.top() + std::clamp((top - value.y()) / span, -10., 10.) * area.height();
        return QPointF(x, y);
    };
    for (const double tick : ticks) {
        const double y = place({first, tick}).y();
        p.setPen(QPen(t.line, 1));
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        p.setPen(t.muted);
        p.drawText(QRectF(0, y - textHeight / 2, axis, textHeight), Qt::AlignRight | Qt::AlignVCenter,
                   name(tick));
    }
    const QRectF footer(area.left(), height() - textHeight - 1, area.width(), textHeight);
    if (last > first) {
        p.drawText(footer, Qt::AlignLeft, clockText(qint64(first), locale()));
        p.drawText(footer, Qt::AlignRight, clockText(qint64(last), locale()));
    } else
        p.drawText(footer, Qt::AlignHCenter, clockText(qint64(last), locale()));

    QList<QPointF> points;
    std::optional<qsizetype> near;
    for (const auto &value : std::as_const(data)) {
        points.append(place(value));
        if (cursor && (!near || std::abs(points.last().x() - cursor->x()) <
                                    std::abs(points.at(*near).x() - cursor->x())))
            near = points.size() - 1;
    }
    const QColor ink = color.isValid() ? color : t.accent;
    p.save();
    p.setClipRect(area.adjusted(-4, -4, 4, 4));
    p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(linePath(points, states && mode == 0 ? 2 : mode));
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.drawEllipse(points.last(), 4, 4);
    if (near) {
        const auto at = points.at(*near);
        p.setPen(QPen(t.muted, 1));
        p.drawLine(QPointF(at.x(), area.top()), QPointF(at.x(), area.bottom()));
        p.setPen(QPen(t.ground, 2));
        p.setBrush(ink);
        p.drawEllipse(at, 5, 5);
    }
    p.restore();
    if (!near)
        return;
    const auto value = data.at(*near);
    const auto text =
        (states ? name(value.y()) : readingText(value.y())) + "   " + clockText(qint64(value.x()), locale());
    QRectF box(0, 0, metrics.horizontalAdvance(text) + 16, textHeight + 8);
    box.moveCenter({points.at(*near).x(), 0});
    box.moveLeft(std::clamp(box.left(), 0., std::max(0., width() - box.width())));
    const bool above = points.at(*near).y() - box.height() - 10 >= 0;
    box.moveTop(above ? points.at(*near).y() - box.height() - 10 : points.at(*near).y() + 10);
    p.setPen(Qt::NoPen);
    p.setBrush(t.ink);
    p.drawRoundedRect(box, 5, 5);
    p.setPen(t.ground);
    p.drawText(box, Qt::AlignCenter, text);
}

Graph::Graph(QWidget *parent, QString path, QString key)
    : QFrame(parent), topic(std::move(path)), field(std::move(key)) {
    setObjectName("card");
    setMinimumSize(250, 280);
    setMaximumHeight(440);
    setAccessibleName(field.isEmpty() ? topic : topic + ", " + field);
    auto column = stack(this, 16, 4);
    auto top = new QHBoxLayout;
    top->setSpacing(6);
    column->addLayout(top);
    auto names = new QVBoxLayout;
    names->setSpacing(1);
    top->addLayout(names, 1);
    auto title = label(this, field.isEmpty() ? topic.section('/', -1) : field, "heading");
    auto source = label(this, topic, "caption");
    for (auto l : {title, source}) {
        l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        l->setToolTip(Qt::convertFromPlainText(accessibleName()));
        names->addWidget(l);
    }
    source->setVisible(title->text() != topic);
    auto more = iconButton(this, Symbol::More, "Options for this card");
    top->addWidget(more, 0, Qt::AlignTop);
    auto line = new QHBoxLayout;
    column->addLayout(line);
    reading = label(this, {}, "cardValue");
    reading->setFont(withTabularDigits(reading->font()));
    reading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    line->addWidget(reading, 1);
    state = label(this, {}, "state");
    line->addWidget(state, 0, Qt::AlignBottom);
    plot = new Plot(this);
    column->addWidget(plot, 1);
    column->addStretch();

    auto menu = new QMenu(more);
    more->setMenu(menu);
    menu->addAction("Open topic", this, &Graph::openRequested);
    hold = menu->addAction("Pause this card");
    hold->setCheckable(true);
    connect(hold, &QAction::toggled, this, [this](bool on) {
        frozen = on ? std::optional(samples) : std::nullopt;
        refresh();
    });
    menu->addAction("Graph settings…", this, &Graph::configure);
    menu->addAction("Move earlier", this, &Graph::moveRequested);
    menu->addAction("Clear collected values", this, [this] {
        samples.clear();
        bytes = 0;
        refresh();
    });
    menu->addSeparator();
    menu->addAction("Remove from dashboard", this, &Graph::removeRequested);
}
void Graph::refresh() {
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto from = interval ? std::optional(now - 1000LL * interval) : std::nullopt;
    QList<QPointF> points;
    QStringList words;
    const Sample *latest = nullptr;
    bool numbers = false;
    const auto &shown = frozen ? *frozen : samples;
    for (const auto &s : shown) {
        if (s.value || !s.word.isEmpty())
            latest = &s;
        numbers |= s.value.has_value();
        if (s.value && (!from || s.time >= *from)) {
            points.append(QPointF(double(s.time), *s.value));
            noteWord(words, *s.value, s.word);
        }
    }
    // The period limits the graph only. The newest value is always worth showing.
    reading->setText(!latest                  ? QString("–")
                     : latest->word.isEmpty() ? readingText(*latest->value)
                                              : latest->word);
    QString text = !latest          ? QString("Waiting for a value")
                   : latest->stored ? storedText
                                    : ageText(now - latest->time);
    if (latest && !latest->stored && text != "now")
        text += " ago";
    state->setText(frozen ? "Paused" : text);
    state->setToolTip(latest && latest->stored ? storedHelp : QString());
    // Text such as "open" has nothing to draw.
    if (textOnly != (latest && !numbers)) {
        textOnly = !textOnly;
        plot->setVisible(!textOnly);
        setMinimumHeight(textOnly ? 0 : 280);
        emit layoutChanged();
    }
    plot->show(points, from, words);
}
void Graph::append(const Message &m, const QList<Leaf> &values) {
    if (m.topic != topic)
        return;
    const auto value =
        std::find_if(values.cbegin(), values.cend(), [this](const Leaf &l) { return l.path == field; });
    Sample sample{m.time, {}, {}, m.retained, m.size()};
    if (value != values.cend()) {
        sample.value = value->number;
        if (!value->number || value->word())
            sample.word = value->text.left(200).simplified();
    }
    appendHistory(samples, bytes, std::move(sample), 500, 10000000);
}
void Graph::configure() {
    QDialog dialog(this);
    dialog.setWindowTitle("Graph settings");
    auto column = stack(&dialog, 20, 14);
    auto period = new Choice(&dialog, "Time shown", intervalNames);
    period->setCurrentIndex(std::max<int>(0, int(intervals.indexOf(interval))));
    column->addWidget(labelled(&dialog, "Time shown", period));
    auto style = new Choice(&dialog, "Line", curves);
    style->setCurrentIndex(plot->mode);
    column->addWidget(labelled(&dialog, "Line", style));
    auto size = new Choice(&dialog, "Card width", {"Fit automatically", "Full width", "Half", "One third"});
    size->setCurrentIndex(automaticWidth ? 0 : 6 / span);
    column->addWidget(labelled(&dialog, "Card width", size));
    auto range = new QHBoxLayout;
    range->setSpacing(12);
    auto lowest = input(&dialog, "Lowest value", "Automatic"),
         highest = input(&dialog, "Highest value", "Automatic");
    if (plot->low)
        lowest->setText(readingText(*plot->low));
    if (plot->high)
        highest->setText(readingText(*plot->high));
    range->addWidget(labelled(&dialog, "Lowest value", lowest));
    range->addWidget(labelled(&dialog, "Highest value", highest));
    column->addLayout(range);
    QColor chosen = plot->color;
    auto swatch = button(&dialog, "Choose line colour…");
    const auto showColor = [swatch, &chosen] {
        QPixmap sample(16, 16);
        sample.fill(chosen.isValid() ? chosen : theme().accent);
        swatch->setIcon(sample);
    };
    showColor();
    connect(swatch, &QPushButton::clicked, &dialog, [&] {
        const auto picked = QColorDialog::getColor(chosen.isValid() ? chosen : theme().accent, &dialog);
        if (picked.isValid())
            chosen = picked;
        showColor();
    });
    column->addWidget(swatch);
    auto problem = label(&dialog, {}, "error");
    problem->hide();
    column->addWidget(problem);
    auto actions = new QHBoxLayout;
    actions->addStretch();
    auto cancel = button(&dialog, "Cancel"), apply = button(&dialog, "Apply", "primary");
    apply->setDefault(true);
    actions->addWidget(cancel);
    actions->addWidget(apply);
    column->addLayout(actions);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    connect(apply, &QPushButton::clicked, &dialog, [&] {
        bool okLow = false, okHigh = false;
        const double a = lowest->text().toDouble(&okLow), b = highest->text().toDouble(&okHigh);
        if ((!lowest->text().isEmpty() && !okLow) || (!highest->text().isEmpty() && !okHigh) ||
            (okLow && okHigh && a >= b)) {
            problem->setText("Enter numbers, with the lowest value below the highest.");
            problem->show();
            return;
        }
        plot->low = okLow ? std::optional(a) : std::nullopt;
        plot->high = okHigh ? std::optional(b) : std::nullopt;
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted)
        return;
    plot->mode = style->currentIndex();
    plot->color = chosen;
    interval = intervals.value(period->currentIndex());
    automaticWidth = size->currentIndex() == 0;
    span = 6 / std::max(1, size->currentIndex());
    refresh();
    emit layoutChanged();
}
QJsonObject Graph::save() const {
    QJsonObject values{{"topic", topic}, {"field", field}, {"interval", interval}, {"mode", plot->mode}};
    if (plot->color.isValid())
        values["color"] = plot->color.name();
    if (!automaticWidth)
        values["span"] = span;
    if (plot->low)
        values["low"] = *plot->low;
    if (plot->high)
        values["high"] = *plot->high;
    return values;
}
void Graph::restore(const QJsonObject &obj) {
    const int seconds = obj["interval"].toInt(), units = obj["span"].toInt();
    interval = intervals.contains(seconds) ? seconds : 0;
    plot->mode = std::clamp(obj["mode"].toInt(), 0, int(curves.size()) - 1);
    automaticWidth = !obj.contains("span");
    span = units == 2 || units == 3 ? units : 6;
    plot->color = QColor(obj["color"].toString());
    plot->low = obj["low"].isDouble() ? std::optional(obj["low"].toDouble()) : std::nullopt;
    plot->high = obj["high"].isDouble() ? std::optional(obj["high"].toDouble()) : std::nullopt;
    if (plot->low && plot->high && *plot->low >= *plot->high) {
        plot->low.reset();
        plot->high.reset();
    }
    refresh();
}

Dashboard::Dashboard(QWidget *parent) : QScrollArea(parent) {
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    auto page = new QWidget(this);
    page->setObjectName("content");
    auto column = stack(page, 20, 16);
    empty = new QWidget(page);
    auto text = stack(empty, 0, 8);
    text->addStretch();
    text->addWidget(label(empty, "Pin the values you want to keep an eye on", "title"), 0, Qt::AlignHCenter);
    text->addWidget(label(empty, "Open a topic, then choose Pin to dashboard.", "muted"), 0,
                    Qt::AlignHCenter);
    text->addSpacing(8);
    auto go = button(empty, "Browse topics", "primary");
    text->addWidget(go, 0, Qt::AlignHCenter);
    text->addStretch();
    connect(go, &QPushButton::clicked, this, &Dashboard::exploreRequested);
    column->addWidget(empty, 1);
    grid = new QGridLayout;
    grid->setSpacing(16);
    for (int i = 0; i < 6; ++i)
        grid->setColumnStretch(i, 1);
    column->addLayout(grid, 1);
    column->addStretch();
    setWidget(page);
}
bool Dashboard::contains(const QString &topic, const QString &field) const {
    return std::any_of(graphs.cbegin(), graphs.cend(),
                       [&](const Graph *g) { return g->topic == topic && g->field == field; });
}
Dashboard::PinResult Dashboard::pin(const QString &topic, const QString &field, const History &history) {
    if (contains(topic, field))
        return PinResult::Duplicate;
    if (graphs.size() >= 32)
        return PinResult::Full;
    auto g = new Graph(widget(), topic, field);
    graphs.append(g);
    for (const auto &m : history.messages)
        g->append(m, leaves(m.payload));
    g->refresh();
    connect(g, &Graph::layoutChanged, this, &Dashboard::arrange);
    connect(g, &Graph::openRequested, this, [this, g] { emit openRequested(g->topic); });
    connect(g, &Graph::removeRequested, this, [this, g] {
        graphs.removeAll(g);
        g->hide();
        g->deleteLater();
        arrange();
    });
    connect(g, &Graph::moveRequested, this, [this, g] {
        const auto index = graphs.indexOf(g);
        if (index > 0)
            graphs.swapItemsAt(index, index - 1);
        arrange();
    });
    g->show();
    arrange();
    return PinResult::Added;
}
void Dashboard::arrange() {
    while (auto item = grid->takeAt(0))
        delete item;
    int row = 0, column = 0;
    const int automatic = graphs.size() >= 5 ? 2 : graphs.size() >= 2 ? 3 : 6;
    for (auto g : graphs) {
        const int span = g->automaticWidth ? automatic : g->span;
        if (column + span > 6) {
            ++row;
            column = 0;
        }
        grid->addWidget(g, row, column, 1, span, g->textOnly ? Qt::AlignTop : Qt::Alignment());
        column += span;
    }
    empty->setVisible(graphs.isEmpty());
    persist();
    emit changed();
}
void Dashboard::append(const Message &m) {
    std::optional<QList<Leaf>> values;
    for (auto g : graphs) {
        if (g->topic != m.topic)
            continue;
        if (!values)
            values = leaves(m.payload);
        g->append(m, *values);
    }
}
void Dashboard::refresh() {
    for (auto g : graphs)
        g->refresh();
}
void Dashboard::clear() {
    profileId.clear();
    for (auto g : graphs) {
        g->hide();
        g->deleteLater();
    }
    graphs.clear();
    arrange();
}
void Dashboard::persist() const {
    if (profileId.isEmpty())
        return;
    QJsonArray layout;
    for (const auto g : graphs)
        layout.append(g->save());
    QSettings().setValue("charts/" + profileId, QJsonDocument(layout).toJson(QJsonDocument::Compact));
}
void Dashboard::loadProfile(const QString &id) {
    clear();
    const auto raw = QSettings().value("charts/" + id).toByteArray();
    if (raw.size() <= 4 * 1024 * 1024) {
        for (const auto value : QJsonDocument::fromJson(raw).array()) {
            const auto o = value.toObject();
            const auto topic = o["topic"].toString(), field = o["field"].toString();
            if (!validTopic(topic) || topic.size() > 4096 || field.size() > 4096)
                continue;
            if (pin(topic, field, {}) == PinResult::Added)
                graphs.last()->restore(o);
        }
    }
    arrange();
    profileId = id;
}
