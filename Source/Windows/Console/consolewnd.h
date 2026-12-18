#ifndef CONSOLEWND_H
#define CONSOLEWND_H
#include <QWidget>
#include <QCompleter>
#include "Utility/log.h"

namespace Ui {
class ConsoleWnd;
}

class ConsoleWnd : public QWidget
{
    Q_OBJECT

public:
    explicit ConsoleWnd(QWidget *parent = nullptr);
    ~ConsoleWnd();
    void     printMessage(QString msg, bool exeStatus);
    /* Replace the autocomplete command list (e.g. CLP commands instead of EPP). */
    void     setCommandList(const QStringList &commands);


signals:
    void sigControlMsgSend(const QString &text);

private slots:
    void onSendControlMsgClicked();
    void onOkRecieved();
    void onProcessScriptPusb();
private:
    Ui::ConsoleWnd *ui;
    Log             logUtil;

    QStringList     entries;
    int             lastIndex;

    void sendCommandBatch(const QString &batch);
    void sendNextBatchCommand();

protected:
    void keyPressEvent(QKeyEvent *event);

private:
    QCompleter *completer;
    QStringList pendingCommands;
    bool        isBatchSending;


};

#endif // CONSOLEWND_H
