#pragma once
#include "command.h"
#include "mqtt.h"
#include "setup.h"
#include "topic_view.h"
#include <deque>

enum TopicRole { Path = Qt::UserRole, Part, Arrival, Messages, Topics, FlashUntil, Received, Stored };
enum TopicColumn { NameColumn, ValueColumn, AgeColumn };
inline constexpr int topicFlashMs = 1200;
// Largest group that opens by itself, for each choice in the settings.
inline const QList<int> expandLimits{0, 5, 15, 30, 1000000};

// A topic list that stays still while topics come and go. The picked row keeps its place on screen,
// or when it is out of sight, the first visible row does.
class TopicTree final : public QTreeWidget {
  public:
    explicit TopicTree(QWidget *parent);
    struct Place {
        QString path;
        int y = 0;
    };
    std::optional<Place> place() const;
    void restore(QTreeWidgetItem *item, int y);
    void release() { reach = 0; }

  protected:
    void updateGeometries() override;
    void resizeEvent(QResizeEvent *event) override;

  private:
    // How far the list can scroll even when its rows end sooner, so that a row near the end can be
    // held in place. The extra room goes away as the user scrolls back up.
    int reach = 0;
    bool measuring = false;
};

class Window final : public QMainWindow {
    Q_OBJECT
  public:
    explicit Window(bool preview = false);
    ~Window() override;
    void capture(QString path);

  protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    struct Node {
        QTreeWidgetItem *item{};
        History history;
        quint64 total = 0, own = 0;
        int topics = 0;
        bool flashPending = false;
        bool manualExpansion = false;
        bool active() const {
            return !history.messages.isEmpty() && !history.messages.last().payload.isEmpty();
        }
    };
    struct Preferences {
        int appearance = 0, expand = 2, order = 0;
        bool highlight = true, hover = false;
        double scale = 1;
        QString locale;
    };
    bool isolated;
    Preferences preferences;
    Qt::ColorScheme requestedScheme = Qt::ColorScheme::Unknown;
    QStackedWidget *pages, *places;
    Setup *setup;
    Client *client;
    Dashboard *dashboard;
    TopicView *view;
    CommandBar *command;
    TopicTree *tree;
    QLineEdit *search;
    QLabel *connectionName, *status, *found, *toast, *bannerText;
    QFrame *banner;
    QPushButton *hold, *bannerButton, *topicsTab, *dashboardTab;
    QAction *holdAction, *disconnectAction;
    QTimer *notification, *refresh, *clock, *deletion;
    QMap<QString, Node> nodes;
    QSet<QString> dirty;
    std::deque<Message> buffered;
    QStringList toClear, log;
    qsizetype pausedBytes = 0, used = 0;
    quint64 sequence = 0;
    std::optional<QString> selected;
    bool paused = false, filterChanged = false, changed = false, live = false, overflow = false;
    QString trouble, picture;
    Profile active;

    void makeMenu();
    QWidget *makeTopBar(QWidget *parent);
    QWidget *makeSidebar(QWidget *parent);
    void showSettings();
    void loadPreferences();
    void savePreferences();
    void applyPreferences();
    void showPlace(int index);
    void updateStatus();
    void updateBanner();
    void showStatus(const QString &message);
    void placeToast();

    void begin(Profile profile);
    void online();
    void reset();
    void lost(const QString &why, bool retrying);
    void receive(Message m);
    void apply(const Message &m);
    void pruneEmptyLeaf(QTreeWidgetItem *item);
    void flushIncoming();
    void redraw();
    void autoExpand(Node &node, bool open);
    void renderNode(Node &node);
    void filter();
    void sort(bool everything = false);
    void pause();
    void selection();
    void openTopic(const QString &path);
    void updateDetail();
    void updatePin();
    void pinField(const QString &topic, const QString &field);
    void send(const Command &command);
    void erase(bool recursive);
    void nextDeletion();
    void snapshot();
    CommandBar::Source commandSource();
};
