#pragma once
#include "theme.h"

// The first page: choose a saved connection, or describe a new one.
class Setup final : public QWidget {
    Q_OBJECT
  public:
    Setup(QWidget *parent, bool temporary);
    void busy(bool on);
    void focusName();
    void showProblem(const QString &text);
    // Keeps the connections after one has worked, so that its dashboard is found next time.
    bool remember();
  signals:
    void launch(Profile profile);
    void cancel();
    void notify(QString text);

  protected:
    void keyPressEvent(QKeyEvent *event) override;

  private:
    QList<Profile> profiles;
    bool isolated, loading = false, working = false, changes = false;
    QListWidget *list, *subscriptions;
    QLabel *heading, *problem, *unsaved;
    QVBoxLayout *outer;
    QScrollArea *scroll;
    QWidget *form, *example, *pathBox;
    QLineEdit *name, *host, *port, *user, *password, *path, *clientId, *filter;
    Choice *protocol;
    QCheckBox *tls, *verify;
    QPushButton *connectButton, *eye, *add, *save, *remove;
    QMap<QString, QLineEdit *> files;
    QSet<QString> forgotten, editedPasswords;
    void makeForm(QVBoxLayout *column);
    void makeOptions(QWidget *body);
    void load();
    void persist();
    bool write() const;
    void select(int row);
    void updateProfile();
    void refresh(int row);
    void create();
    void erase();
    void toggle();
    QString startText() const;
    void addFilter();
    void showFilters();
};
