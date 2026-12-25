#pragma once
#include "core.h"
#include <QtWidgets>

// Colours are named after what they mean, not how they look.
struct Theme {
    bool dark = false;
    QColor ground, panel, field, line, ink, muted, accent, accentFill, selected, fresh, good, warning, bad,
        control;
};
const Theme &theme();
void setTheme(bool dark);
QPalette themePalette();
QString themeSheet(double scale);

enum class Symbol {
    Search,
    Pause,
    Resume,
    Send,
    Settings,
    Copy,
    Check,
    Pin,
    More,
    Add,
    Eye,
    Hidden,
    Down,
    Right,
    Close
};
// Icons follow the theme and the enabled state each time they are painted.
QIcon icon(Symbol symbol, bool onAccent = false);

template <class L = QVBoxLayout> L *stack(QWidget *parent, int margin = 0, int gap = 0) {
    auto layout = new L(parent);
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(gap);
    return layout;
}
QLabel *label(QWidget *parent, const QString &text, const QString &name = {});
// kind: "primary", "secondary", "quiet" or "danger"
QPushButton *button(QWidget *parent, const QString &text, const QString &kind = "secondary");
QPushButton *iconButton(QWidget *parent, Symbol symbol, const QString &name);
QLineEdit *input(QWidget *parent, const QString &name, const QString &placeholder = {});
QWidget *labelled(QWidget *parent, const QString &caption, QWidget *control, const QString &help = {});
QFont withTabularDigits(QFont font);

class Choice final : public QComboBox {
  public:
    Choice(QWidget *parent, const QString &name, const QStringList &items = {});

  protected:
    void paintEvent(QPaintEvent *event) override;
    // Scrolling a page must not change a setting the pointer happens to pass.
    void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

// Drawn here so that its box follows the theme on every system.
class Check final : public QCheckBox {
  public:
    Check(const QString &text, QWidget *parent);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

  protected:
    bool hitButton(const QPoint &point) const override;
    void paintEvent(QPaintEvent *event) override;
};

// A heading that opens and closes the content below it.
class Disclosure final : public QWidget {
  public:
    Disclosure(QWidget *parent, const QString &title);
    QWidget *body() const { return content; }
    void open(bool on) { toggle->setChecked(on); }

  private:
    QPushButton *toggle;
    QWidget *content;
};
