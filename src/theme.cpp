#include "theme.h"
#include <QIconEngine>

namespace {
Theme makeTheme(bool dark) {
    if (dark)
        return {true,      "#15191e", "#1c2229", "#222a32", "#36414c", "#e9eef3", "#a7b3bf", "#9dbbff",
                "#3a66db", "#2b3b58", "#4b3b0c", "#74cf9f", "#f0bd62", "#ff9d94", "#6d7a87"};
    return {false,     "#ffffff", "#f3f5f8", "#ffffff", "#d5dce3", "#17212b", "#53606d", "#1f50c8",
            "#1f50c8", "#dfe8fb", "#ffe9a8", "#19734a", "#8a5200", "#b3261e", "#84909c"};
}
Theme current = makeTheme(false);

class LineIcon final : public QIconEngine {
  public:
    LineIcon(Symbol kind, bool accent) : symbol(kind), onAccent(accent) {}
    QIconEngine *clone() const override { return new LineIcon(symbol, onAccent); }
    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State) override {
        QColor color = onAccent ? QColor(Qt::white) : current.ink;
        if (mode == QIcon::Disabled)
            color.setAlphaF(0.4F);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(rect.topLeft());
        p->scale(rect.width() / 20., rect.height() / 20.);
        p->setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        draw(*p, color);
        p->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap image(size);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return image;
    }

  private:
    void draw(QPainter &p, const QColor &color) const {
        auto line = [&p](double a, double b, double c, double d) {
            p.drawLine(QPointF(a, b), QPointF(c, d));
        };
        switch (symbol) {
        case Symbol::Search:
            p.drawEllipse(QPointF(8.5, 8.5), 5, 5);
            line(12.3, 12.3, 16.5, 16.5);
            break;
        case Symbol::Pause:
            line(7, 4.5, 7, 15.5);
            line(13, 4.5, 13, 15.5);
            break;
        case Symbol::Resume:
            p.drawPolygon(QPolygonF{{6.5, 4.5}, {15.5, 10}, {6.5, 15.5}});
            break;
        case Symbol::Send:
            p.drawPolygon(QPolygonF{{3.5, 4}, {17, 10}, {3.5, 16}, {6, 10}});
            line(6, 10, 11, 10);
            break;
        case Symbol::Settings:
            for (const auto &[y, x] : QList<QPair<double, double>>{{5.5, 12.5}, {10, 7}, {14.5, 11}}) {
                line(3.5, y, x - 1.8, y);
                line(x + 1.8, y, 16.5, y);
                p.drawEllipse(QPointF(x, y), 1.8, 1.8);
            }
            break;
        case Symbol::Copy:
            p.drawRoundedRect(QRectF(7, 7, 9.5, 9.5), 1.5, 1.5);
            p.drawPolyline(QPolygonF{{13, 4}, {5, 4}, {4, 5}, {4, 13}});
            break;
        case Symbol::Check:
            p.drawPolyline(QPolygonF{{4, 10.5}, {8.2, 14.5}, {16, 5.5}});
            break;
        case Symbol::Pin:
            p.drawPolygon(QPolygonF{{7, 3.5}, {13, 3.5}, {12.4, 8.5}, {15, 11.5}, {5, 11.5}, {7.6, 8.5}});
            line(10, 11.5, 10, 17);
            break;
        case Symbol::More:
            p.setPen(Qt::NoPen);
            p.setBrush(color);
            for (double x : {4.5, 10., 15.5})
                p.drawEllipse(QPointF(x, 10), 1.5, 1.5);
            break;
        case Symbol::Add:
            line(10, 4, 10, 16);
            line(4, 10, 16, 10);
            break;
        case Symbol::Eye:
        case Symbol::Hidden: {
            QPainterPath lid(QPointF(2.5, 10));
            lid.quadTo(10, 1.5, 17.5, 10);
            lid.quadTo(10, 18.5, 2.5, 10);
            p.drawPath(lid);
            p.drawEllipse(QPointF(10, 10), 2.2, 2.2);
            if (symbol == Symbol::Hidden)
                line(4, 16, 16, 4);
            break;
        }
        case Symbol::Down:
            p.drawPolyline(QPolygonF{{5.5, 8}, {10, 12.5}, {14.5, 8}});
            break;
        case Symbol::Right:
            p.drawPolyline(QPolygonF{{8, 5.5}, {12.5, 10}, {8, 14.5}});
            break;
        case Symbol::Close:
            line(5, 5, 15, 15);
            line(15, 5, 5, 15);
            break;
        }
    }
    Symbol symbol;
    bool onAccent;
};
} // namespace

const Theme &theme() {
    return current;
}
void setTheme(bool dark) {
    current = makeTheme(dark);
}
QPalette themePalette() {
    const auto &t = current;
    QPalette p = QApplication::style()->standardPalette();
    for (auto [role, color] : QList<QPair<QPalette::ColorRole, QColor>>{{QPalette::Window, t.ground},
                                                                        {QPalette::Base, t.field},
                                                                        {QPalette::AlternateBase, t.panel},
                                                                        {QPalette::Button, t.field},
                                                                        {QPalette::Text, t.ink},
                                                                        {QPalette::WindowText, t.ink},
                                                                        {QPalette::ButtonText, t.ink},
                                                                        {QPalette::PlaceholderText, t.muted},
                                                                        {QPalette::Highlight, t.selected},
                                                                        {QPalette::HighlightedText, t.ink},
                                                                        {QPalette::Accent, t.accentFill},
                                                                        {QPalette::ToolTipBase, t.panel},
                                                                        {QPalette::ToolTipText, t.ink},
                                                                        {QPalette::Mid, t.line}})
        p.setColor(role, color);
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, t.muted);
    return p;
}
QString themeSheet(double scale) {
    QString sheet = R"css(
QWidget { color: @ink; font-size: 14px; }
QMainWindow, QDialog, QWidget#page, QWidget#content { background: @ground; }
QWidget#sidebar, QWidget#topbar, QWidget#command { background: @panel; }
QWidget#topbar { border-bottom: 1px solid @line; }
QWidget#sidebar { border-right: 1px solid @line; }
QWidget#command { border-top: 1px solid @line; }
QScrollArea { border: none; background: transparent; }
QSplitter::handle { background: @line; }
QToolTip { color: @ink; background: @panel; border: 1px solid @line; padding: 4px; }

QLabel#display { font-size: 26px; font-weight: 600; }
QLabel#title { font-size: 20px; font-weight: 600; }
QLabel#heading { font-size: 15px; font-weight: 600; }
QLabel#value { font-size: 40px; font-weight: 600; }
QLabel#cardValue { font-size: 26px; font-weight: 600; }
QLabel#muted, QLabel#caption { color: @muted; }
QLabel#caption { font-size: 12px; }
QLabel#error { color: @bad; }
QLabel#state { font-size: 12px; color: @muted; }
QLabel#toast { color: @ground; background: @ink; border-radius: 6px; padding: 9px 14px; }

QFrame#banner { background: @fresh; }
QFrame#suggestions { background: @field; border: 1px solid @control; border-radius: 6px; }
QFrame#card { background: @ground; border: 1px solid @line; border-radius: 8px; }

QPushButton { border: 1px solid @line; border-radius: 6px; background: @field; padding: 6px 13px; }
QPushButton:hover { border-color: @muted; }
QPushButton:pressed { background: @selected; }
QPushButton:focus { border: 2px solid @accent; padding: 5px 12px; }
QPushButton:disabled { color: @muted; background: transparent; }
QPushButton[kind="primary"] { color: white; background: @fill; border-color: @fill; font-weight: 600; }
QPushButton[kind="primary"]:hover { background: @fillhover; }
QPushButton[kind="primary"]:focus { border: 2px solid @ink; }
QPushButton[kind="primary"]:disabled { color: @muted; background: @line; border-color: @line; }
QPushButton[kind="quiet"], QPushButton[kind="icon"] { border: 1px solid transparent; background: transparent; }
QPushButton[kind="quiet"]:hover, QPushButton[kind="icon"]:hover { background: @selected; }
QPushButton[kind="quiet"]:focus, QPushButton[kind="icon"]:focus { border: 2px solid @accent; }
QPushButton[kind="icon"] { padding: 5px; }
QPushButton[kind="icon"]:focus { padding: 4px; }
QPushButton[kind="danger"] { color: @bad; }
QPushButton[kind="disclosure"] { border: 1px solid transparent; background: transparent; text-align: left; padding: 6px 0; font-size: 15px; font-weight: 600; }
QPushButton[kind="disclosure"]:focus { border: 2px solid @accent; padding: 5px 0; }
QPushButton[kind="tab"] { border: none; border-bottom: 3px solid transparent; border-radius: 0; background: transparent; padding: 0 14px; font-size: 15px; color: @muted; }
QPushButton[kind="tab"]:hover, QPushButton[kind="tab"]:checked { color: @ink; }
QPushButton[kind="tab"]:checked { border-bottom-color: @accent; font-weight: 600; }
QPushButton[kind="tab"]:focus { background: @selected; }
QPushButton::menu-indicator { image: none; width: 0; }

QLineEdit, QPlainTextEdit, QTextBrowser, QComboBox { border: 1px solid @control; border-radius: 6px; background: @field; selection-background-color: @fill; selection-color: white; }
QLineEdit, QPlainTextEdit { placeholder-text-color: @muted; }
QLineEdit { padding: 6px 9px; }
QPlainTextEdit, QTextBrowser { padding: 6px; }
QComboBox { padding: 6px 30px 6px 9px; }
QComboBox::drop-down { width: 0; border: none; }
QComboBox QAbstractItemView { background: @field; border: 1px solid @line; selection-background-color: @selected; selection-color: @ink; }
QLineEdit:focus, QPlainTextEdit:focus, QTextBrowser:focus { border: 2px solid @accent; }
QLineEdit:focus { padding: 5px 8px; }
QPlainTextEdit:focus, QTextBrowser:focus { padding: 5px; }
QComboBox:focus { border: 2px solid @accent; padding: 5px 29px 5px 8px; }
QLineEdit:disabled, QComboBox:disabled { color: @muted; background: transparent; }

QTreeView, QListWidget { border: none; border-left: 3px solid transparent; background: transparent; outline: none; }
QTreeView:focus, QListWidget:focus { border-left-color: @accent; }
QTreeView::item { padding: 5px 4px; border: none; }
QTreeView::item:hover, QListWidget::item:hover { background: @hover; }
QTreeView::item:selected, QListWidget::item:selected { background: @selected; color: @ink; }
QTreeView#table::item { border-bottom: 1px solid @line; }
QHeaderView, QHeaderView::section { background: @ground; border: none; }
QTreeView#topics QHeaderView, QTreeView#topics QHeaderView::section { background: @panel; }
QHeaderView::section { border-bottom: 1px solid @line; color: @muted; font-size: 12px; padding: 4px 7px; }
QMenuBar { background: @panel; }
QMenuBar::item { padding: 3px 9px; background: transparent; }
QMenuBar::item:selected { background: @selected; }
QMenu { background: @field; border: 1px solid @line; padding: 4px; }
QMenu::item { padding: 6px 22px 6px 12px; border-radius: 4px; }
QMenu::item:selected { background: @selected; }
QMenu::item:disabled { color: @muted; }
QMenu::separator { height: 1px; background: @line; margin: 4px 8px; }
QScrollBar { background: transparent; border: none; }
QScrollBar:vertical { width: 10px; }
QScrollBar:horizontal { height: 10px; }
QScrollBar::handle { background: @line; border-radius: 4px; margin: 1px; }
QScrollBar::handle:hover { background: @muted; }
QScrollBar::handle:vertical { min-height: 28px; }
QScrollBar::handle:horizontal { min-width: 28px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
)css";
    const auto &t = current;
    // Longer names first, so "@fill" does not consume the start of "@fillhover".
    for (const auto &[name, color] :
         QList<QPair<QString, QColor>>{{"@fillhover", t.accentFill.darker(115)},
                                       {"@selected", t.selected},
                                       {"@control", t.control},
                                       {"@ground", t.ground},
                                       {"@accent", t.accent},
                                       {"@panel", t.panel},
                                       {"@field", t.field},
                                       {"@fresh", t.fresh},
                                       {"@hover", t.dark ? QColor("#26303a") : QColor("#e9edf2")},
                                       {"@muted", t.muted},
                                       {"@line", t.line},
                                       {"@fill", t.accentFill},
                                       {"@ink", t.ink},
                                       {"@bad", t.bad}})
        sheet.replace(name, color.name());
    static const QRegularExpression size(R"(font-size: (\d+)px)");
    QString result;
    qsizetype end = 0;
    for (auto it = size.globalMatch(sheet); it.hasNext();) {
        const auto match = it.next();
        result += sheet.mid(end, match.capturedStart() - end) +
                  QString("font-size: %1px").arg(qRound(match.captured(1).toInt() * scale));
        end = match.capturedEnd();
    }
    return result + sheet.mid(end);
}

QIcon icon(Symbol symbol, bool onAccent) {
    return QIcon(new LineIcon(symbol, onAccent));
}
QLabel *label(QWidget *parent, const QString &text, const QString &name) {
    auto l = new QLabel(text, parent);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(name);
    return l;
}
QPushButton *button(QWidget *parent, const QString &text, const QString &kind) {
    auto b = new QPushButton(text, parent);
    b->setProperty("kind", kind);
    b->setAutoDefault(false);
    return b;
}
QPushButton *iconButton(QWidget *parent, Symbol symbol, const QString &name) {
    auto b = button(parent, {}, "icon");
    b->setIcon(icon(symbol));
    b->setIconSize({20, 20});
    b->setToolTip(name);
    b->setAccessibleName(name);
    b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    return b;
}
QLineEdit *input(QWidget *parent, const QString &name, const QString &placeholder) {
    auto e = new QLineEdit(parent);
    e->setAccessibleName(name);
    e->setPlaceholderText(placeholder);
    return e;
}
QWidget *labelled(QWidget *parent, const QString &caption, QWidget *control, const QString &help) {
    auto group = new QWidget(parent);
    auto column = stack(group, 0, 4);
    auto title = label(group, caption);
    title->setBuddy(control);
    column->addWidget(title);
    column->addWidget(control);
    if (!help.isEmpty()) {
        auto note = label(group, help, "caption");
        note->setWordWrap(true);
        control->setAccessibleDescription(help);
        column->addWidget(note);
    }
    column->addStretch();
    return group;
}
QFont withTabularDigits(QFont font) {
    font.setFeature("tnum", 1);
    return font;
}
Choice::Choice(QWidget *parent, const QString &name, const QStringList &items) : QComboBox(parent) {
    setAccessibleName(name);
    addItems(items);
    setFocusPolicy(Qt::StrongFocus);
}
void Choice::paintEvent(QPaintEvent *event) {
    QComboBox::paintEvent(event);
    QPainter painter(this);
    icon(Symbol::Down)
        .paint(&painter, QRect(width() - 25, (height() - 16) / 2, 16, 16), Qt::AlignCenter,
               isEnabled() ? QIcon::Normal : QIcon::Disabled);
}
Check::Check(const QString &text, QWidget *parent) : QCheckBox(text, parent) {
    setAttribute(Qt::WA_Hover);
}
QSize Check::sizeHint() const {
    return {26 + fontMetrics().horizontalAdvance(text()) + 6, std::max(24, fontMetrics().height() + 6)};
}
bool Check::hitButton(const QPoint &point) const {
    return rect().contains(point);
}
void Check::paintEvent(QPaintEvent *) {
    const auto &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled())
        p.setOpacity(0.5);
    const QRectF box(1.5, (height() - 17) / 2., 17, 17);
    if (hasFocus()) {
        p.setPen(QPen(t.accent, 1.5));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75), 5, 5);
    }
    p.setPen(QPen(isChecked() ? t.accentFill : t.control, 1.2));
    p.setBrush(isChecked() ? t.accentFill : t.field);
    p.drawRoundedRect(box, 4, 4);
    if (isChecked())
        ::icon(Symbol::Check, true).paint(&p, box.toRect().adjusted(1, 1, -1, -1));
    p.setPen(t.ink);
    p.drawText(rect().adjusted(27, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
}
Disclosure::Disclosure(QWidget *parent, const QString &title)
    : QWidget(parent), toggle(button(this, title, "disclosure")), content(new QWidget(this)) {
    auto column = stack(this, 0, 6);
    toggle->setCheckable(true);
    toggle->setIcon(icon(Symbol::Right));
    toggle->setIconSize({16, 16});
    column->addWidget(toggle);
    column->addWidget(content);
    content->hide();
    connect(toggle, &QPushButton::toggled, content, [this](bool on) {
        toggle->setIcon(icon(on ? Symbol::Down : Symbol::Right));
        content->setVisible(on);
    });
}
