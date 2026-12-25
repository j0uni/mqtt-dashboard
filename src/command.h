#pragma once
#include "theme.h"

// One line for sending messages, with completion for topics, options and earlier messages.
class CommandBar final : public QWidget {
    Q_OBJECT
  public:
    struct Topic {
        QString path, value;
    };
    // The window owns the topics. The bar asks for them only while someone is typing.
    struct Source {
        std::function<QList<Topic>(const QString &typed, int limit)> topics;
        std::function<std::optional<QString>(const QString &topic)> value;
        std::function<QStringList(const QString &topic)> messages;
    };
    CommandBar(QWidget *parent, Source source);
    ~CommandBar() override;
    void compose(const QString &topic);
    void focus();
    void setOnline(bool on);
    void reset();
  signals:
    void sendRequested(Command command);

  public slots:
    void confirm(const QString &text);

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    struct Suggestion {
        QString insert, title, note;
    };
    Source source;
    QPlainTextEdit *line;
    QLabel *hint;
    QPushButton *send, *tidy;
    QPointer<QFrame> popup;
    QListWidget *list;
    QStringList sent;
    qsizetype recalled = -1;
    bool online = false, chosen = false, inserting = false;
    void changed();
    void explain();
    void suggest();
    void accept(int row);
    void submit();
    void recall(int step);
    void replace(const QString &text);
};
