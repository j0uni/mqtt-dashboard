#pragma once
#include "theme.h"

struct ChartDomain {
    double bottom, top;
};
ChartDomain chartDomain(const QList<QPointF> &points, std::optional<double> low = {},
                        std::optional<double> high = {});
QList<double> chartTicks(ChartDomain domain, double height);
QPainterPath linePath(const QList<QPointF> &points, int mode);
QString clockText(qint64 time, const QLocale &locale);

// Remembers what the states 0 and 1 are called.
void noteWord(QStringList &words, double value, const QString &word);

// Draws one series. The topic page uses it bare, the dashboard puts it on a card.
class Plot final : public QWidget {
    Q_OBJECT
  public:
    explicit Plot(QWidget *parent);
    void show(const QList<QPointF> &points, std::optional<qint64> from = {}, const QStringList &names = {});
    std::optional<double> low, high;
    int mode = 0;
    QColor color;

  protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

  private:
    QList<QPointF> data;
    std::optional<qint64> start;
    QStringList words; // what 0 and 1 are called, for readings such as ON and OFF
    std::optional<QPointF> cursor;
};

class Graph final : public QFrame {
    Q_OBJECT
  public:
    Graph(QWidget *parent, QString topic, QString field);
    QJsonObject save() const;
    void restore(const QJsonObject &obj);
    QString topic, field;
    int span = 6;
    bool automaticWidth = true;
    bool textOnly = false; // nothing to draw, so the card is low
    void append(const Message &message, const QList<Leaf> &values);
    void refresh();
  signals:
    void removeRequested();
    void moveRequested();
    void openRequested();
    void layoutChanged();

  private:
    struct Sample {
        qint64 time;
        std::optional<double> value;
        QString word; // a reading that is not a number, or a state such as ON
        bool stored = false;
        qsizetype encodedSize;
        qsizetype size() const { return encodedSize; }
    };
    QList<Sample> samples;
    std::optional<QList<Sample>> frozen;
    QLabel *reading, *state;
    Plot *plot;
    QAction *hold;
    qsizetype bytes = 0;
    int interval = 0;
    void configure();
};

class Dashboard final : public QScrollArea {
    Q_OBJECT
  public:
    explicit Dashboard(QWidget *parent);
    enum class PinResult { Added, Duplicate, Full };
    PinResult pin(const QString &topic, const QString &field, const History &history);
    bool contains(const QString &topic, const QString &field) const;
    qsizetype count() const { return graphs.size(); }
    void append(const Message &message);
    void clear();
    void loadProfile(const QString &id);
    void refresh();
  signals:
    void openRequested(QString topic);
    void exploreRequested();
    void changed();

  private:
    QString profileId;
    QWidget *empty;
    QGridLayout *grid;
    QList<Graph *> graphs;
    void arrange();
    void persist() const;
};
