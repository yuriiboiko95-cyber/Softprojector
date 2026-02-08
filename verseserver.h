#ifndef VERSESERVER_H
#define VERSESERVER_H

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QList>

class VerseServer : public QObject
{
    Q_OBJECT
public:
    explicit VerseServer(QObject *parent = 0);
    bool start(quint16 port = 8080);
    void broadcastVerse(const QString &verse);
    void broadcastClear();

private slots:
    void newConnection();
    void readyRead();
    void clientDisconnected();

private:
    QTcpServer server;
    QList<QTcpSocket*> clients;
    void sendHttpResponse(QTcpSocket *sock, const QByteArray &body);
    void acceptSse(QTcpSocket *sock);
};

extern VerseServer *gVerseServer;

#endif // VERSESERVER_H
