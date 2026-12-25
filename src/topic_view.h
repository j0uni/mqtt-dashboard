#pragma once
#include "charts.h"

struct TopicState {
    struct Child {
        QString path, value;
        qint64 time;
        bool stored;
    };
    QString path;
    QList<Message> messages;
    quint64 own = 0, total = 0;
    int topics = 0;
    QList<Child> children;
};

// Everything about the selected topic: its value now, how it changed, and the message behind it.
class TopicView final : public QScrollArea {
    Q_OBJECT
  public:
    explicit TopicView(QWidget *parent);
    void show(TopicState next);
    void clear(const QString &heading, const QString &text);
    void tick();
    void setPinned(bool on);
    void refreshTheme();
    QString topic() const { return state.path; }
    QString field() const { return selectedField; }
  signals:
    void composeRequested(QString topic);
    void openRequested(QString topic);
    void pinRequested(QString topic, QString field);
    void clearRequested(bool group);
    void copied(QString what);
    void fieldChanged();

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    TopicState state;
    QString selectedField;
    std::optional<quint64> compared;
    QStackedWidget *pages;
    QWidget *page;
    QLabel *emptyTitle, *emptyText, *parents, *title, *age, *value, *change, *fieldsTitle, *graphTitle,
        *messageTitle;
    QWidget *graphBox, *historyBox, *messageBox;
    QTreeWidget *fields, *history;
    QPushButton *pin, *compose;
    QAction *copyValue, *clearOne, *clearGroup;
    Plot *plot;
    Choice *mode;
    QTextBrowser *text;
    Disclosure *details;
    QLabel *facts;
    void compare(QTreeWidgetItem *item);
    void showFields();
    void showChildren();
    void showGraph();
    void showHistory();
    void showMessage();
};
