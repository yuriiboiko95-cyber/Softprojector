#include "verseserver.h"
#include <QDateTime>
#include <QDebug>
#include <QAbstractSocket>

VerseServer *gVerseServer = 0;

VerseServer::VerseServer(QObject *parent) : QObject(parent)
{
}

bool VerseServer::start(quint16 port)
{
    if(!connect(&server, SIGNAL(newConnection()), this, SLOT(newConnection()))) {
        qWarning() << "[VerseServer] Failed to connect newConnection signal";
        return false;
    }
    bool result = server.listen(QHostAddress::Any, port);
    if(result) {
        qDebug() << "[VerseServer] Successfully listening on 0.0.0.0:" << port;
        qDebug() << "[VerseServer] OBS can connect to: http://<YOUR_PC_IP>:" << port << "/";
    } else {
        qWarning() << "[VerseServer] Failed to listen on port" << port << ":" << server.errorString();
    }
    return result;
}

void VerseServer::newConnection()
{
    QTcpSocket *sock = server.nextPendingConnection();
    qDebug() << "[VerseServer] New TCP connection from" << sock->peerAddress().toString() << ":" << sock->peerPort();
    connect(sock, SIGNAL(readyRead()), this, SLOT(readyRead()));
    connect(sock, SIGNAL(disconnected()), this, SLOT(clientDisconnected()));
}

void VerseServer::readyRead()
{
    QTcpSocket *sock = qobject_cast<QTcpSocket*>(sender());
    if(!sock) return;
    QByteArray req = sock->readAll();
    qDebug() << "[VerseServer] HTTP request from" << sock->peerAddress().toString() << ":" << sock->peerPort();
    qDebug() << "[VerseServer] Request:" << req.left(200);
    
    if(req.startsWith("GET ")) {
        int sp1 = req.indexOf(' ');
        int sp2 = req.indexOf(' ', sp1+1);
        QString path = QString::fromUtf8(req.mid(sp1+1, sp2-sp1-1));
        qDebug() << "[VerseServer] Requested path:" << path;
        if(path == "/events") {
            qDebug() << "[VerseServer] Client requesting SSE /events endpoint";
            acceptSse(sock);
        } else {
            QByteArray html =
                "<!doctype html><html><head><meta charset='utf-8'><title>SoftProjector Verse Display</title>"
                "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                "<style>"
                "html,body{height:100%;margin:0;background:transparent;}"
                "body{font-family:Arial,Helvetica,sans-serif;color:#fff;-webkit-font-smoothing:antialiased;}"
                ".lower-third{position:fixed;left:0;right:0;bottom:6%;display:flex;justify-content:center;pointer-events:none;}"
                ".lt-wrap{max-width:90%;background:rgba(0,0,0,0.55);backdrop-filter:blur(4px);border-radius:8px;padding:8px 14px;box-sizing:border-box;display:flex;align-items:center;transform:translateY(20px);opacity:0;transition:all 300ms ease-out;}"
                ".lt-text{font-size:24px;line-height:1.3;text-align:left;word-wrap:break-word;white-space:pre-wrap;}"
                ".lt-hidden{opacity:0;transform:translateY(20px);pointer-events:none;}"
                ".lt-visible{opacity:1;transform:translateY(0);}"
                "</style></head><body>"
                "<div class='lower-third'>"
                "  <div id='lt' class='lt-wrap lt-hidden'>"
                "    <div class='lt-text' id='v'></div>"
                "  </div>"
                "</div>"
                "<script>"
                "var es=new EventSource('/events');"
                "es.onmessage=function(e){"
                "  var verseDiv=document.getElementById('v');"
                "  var wrap=document.getElementById('lt');"
                "  if(e.data.trim()===''){"
                "    verseDiv.innerText='';"
                "    wrap.classList.remove('lt-visible');"
                "    wrap.classList.add('lt-hidden');"
                "  } else {"
                "    verseDiv.innerText=e.data;"
                "    wrap.classList.remove('lt-hidden');"
                "    wrap.classList.add('lt-visible');"
                "  }"
                "};"
                "es.onerror=function(){console.log('SSE connection lost');};"
                "</script></body></html>";
            sendHttpResponse(sock, html);
            sock->disconnectFromHost();
        }
    }
}

void VerseServer::sendHttpResponse(QTcpSocket *sock, const QByteArray &body)
{
    QByteArray hdr = "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                     "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
    sock->write(hdr);
    sock->write(body);
    sock->flush();
}

void VerseServer::acceptSse(QTcpSocket *sock)
{
    qDebug() << "[VerseServer] SSE Client connected from" << sock->peerAddress().toString() << ":" << sock->peerPort();
    QByteArray hdr = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n";
    sock->write(hdr);
    sock->flush();
    if(!clients.contains(sock)) {
        clients.append(sock);
        qDebug() << "[VerseServer] Total SSE clients now:" << clients.size();
    }
}

void VerseServer::clientDisconnected()
{
    QTcpSocket *sock = qobject_cast<QTcpSocket*>(sender());
    qDebug() << "[VerseServer] SSE Client disconnected from" << sock->peerAddress().toString() << ":" << sock->peerPort();
    clients.removeAll(sock);
    qDebug() << "[VerseServer] Total SSE clients now:" << clients.size();
    sock->deleteLater();
}

void VerseServer::broadcastVerse(const QString &verse)
{
    qDebug() << "[VerseServer] broadcastVerse() called with:" << verse.left(100) << (verse.length() > 100 ? "..." : "");
    qDebug() << "[VerseServer] Verse length:" << verse.length() << "characters";
    qDebug() << "[VerseServer] Active SSE clients:" << clients.size();
    
    if(clients.isEmpty()) {
        qDebug() << "[VerseServer] WARNING: No clients connected! Verse not sent.";
        return;
    }
    
    QByteArray data = "data: " + verse.toUtf8().replace('\n',' ') + "\n\n";
    qDebug() << "[VerseServer] Sending SSE data (~" << data.length() << "bytes):" << data.left(100) << (data.length() > 100 ? "..." : "");
    
    int sentCount = 0;
    for(QTcpSocket *c : clients) {
        if(c->state() == QAbstractSocket::ConnectedState) {
            qint64 bytesWritten = c->write(data);
            c->flush();
            sentCount++;
            qDebug() << "[VerseServer] Sent" << bytesWritten << "bytes to client" << c->peerAddress().toString() << ":" << c->peerPort();
        } else {
            qDebug() << "[VerseServer] Client" << c->peerAddress().toString() << "not connected (state:" << c->state() << ")";
        }
    }
    qDebug() << "[VerseServer] Broadcast complete. Sent to" << sentCount << "connected clients";
}

void VerseServer::broadcastClear()
{
    qDebug() << "[VerseServer] broadcastClear() called";
    qDebug() << "[VerseServer] Active SSE clients:" << clients.size();
    
    if(clients.isEmpty()) {
        qDebug() << "[VerseServer] WARNING: No clients connected! Clear signal not sent.";
        return;
    }
    
    QByteArray data = "data: \n\n";
    
    int sentCount = 0;
    for(QTcpSocket *c : clients) {
        if(c->state() == QAbstractSocket::ConnectedState) {
            qint64 bytesWritten = c->write(data);
            c->flush();
            sentCount++;
            qDebug() << "[VerseServer] Sent clear signal to client" << c->peerAddress().toString() << ":" << c->peerPort();
        }
    }
    qDebug() << "[VerseServer] Clear broadcast complete. Sent to" << sentCount << "connected clients";
}
