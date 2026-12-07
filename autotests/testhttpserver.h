// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A minimal HTTP/1.1 server with the LibreSpeed backend endpoints, on the
// loopback interface, so speed tests run without the internet:
//   GET  backend/empty.php            empty 200
//   GET  backend/garbage.php?ckSize=N  N MiB of data
//   POST backend/empty.php            reads the body, empty 200
// Set status to answer every request with another status code.

#include <QHash>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

class TestHttpServer : public QObject
{
public:
    int status = 200;
    int requests = 0;
    qint64 bytesReceived = 0;

    explicit TestHttpServer(QObject *parent = nullptr)
        : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    handle(socket);
                });
                connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
                    m_state.remove(socket);
                    socket->deleteLater();
                });
            }
        });
        m_server.listen(QHostAddress::LocalHost);
    }

    QUrl baseUrl() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/speed/").arg(m_server.serverPort()));
    }

private:
    struct State {
        QByteArray buffer;
        qint64 bodyLeft = -1; // -1: reading headers
        QByteArray method;
        QByteArray path;
    };

    void handle(QTcpSocket *socket)
    {
        State &st = m_state[socket];
        st.buffer += socket->readAll();
        for (;;) {
            if (st.bodyLeft < 0) {
                const qsizetype end = st.buffer.indexOf("\r\n\r\n");
                if (end < 0) {
                    return;
                }
                const QByteArray head = st.buffer.left(end);
                st.buffer.remove(0, end + 4);
                const auto lines = head.split('\n');
                const auto request = lines.value(0).trimmed().split(' ');
                st.method = request.value(0);
                st.path = request.value(1);
                st.bodyLeft = 0;
                for (const auto &line : lines) {
                    if (line.toLower().startsWith("content-length:")) {
                        st.bodyLeft = line.mid(15).trimmed().toLongLong();
                    }
                }
            }
            const qint64 take = std::min<qint64>(st.bodyLeft, st.buffer.size());
            st.buffer.remove(0, take);
            st.bodyLeft -= take;
            bytesReceived += take;
            if (st.bodyLeft > 0) {
                return;
            }
            respond(socket, st);
            st.bodyLeft = -1;
        }
    }

    void respond(QTcpSocket *socket, const State &st)
    {
        ++requests;
        const QUrl url(QString::fromLatin1(st.path));
        QByteArray body;
        if (status == 200 && st.method == "GET" && url.path().endsWith(QLatin1String("garbage.php"))) {
            const int mib = QUrlQuery(url).queryItemValue(QStringLiteral("ckSize")).toInt();
            body = QByteArray(qint64(std::max(1, mib)) * 1048576, 'x');
        }
        QByteArray reply = "HTTP/1.1 " + QByteArray::number(status) + (status == 200 ? " OK" : " Error")
            + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nServer-Timing: app;dur=1\r\n\r\n";
        socket->write(reply + body);
    }

    // Destroyed after the server, whose sockets still report disconnecting.
    QHash<QTcpSocket *, State> m_state;
    QTcpServer m_server;
};
