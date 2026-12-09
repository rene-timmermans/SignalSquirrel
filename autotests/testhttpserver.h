// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A minimal HTTP/1.1 server with the LibreSpeed backend endpoints, on the
// loopback interface, so speed tests run without the internet:
//   GET  backend/empty.php            empty 200
//   GET  backend/garbage.php?ckSize=N  N MiB of data
//   POST backend/empty.php            reads the body, empty 200
// The public fields make it misbehave the way a hostile or misconfigured
// server would.

#include <QHash>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

class TestHttpServer : public QObject
{
public:
    enum Misbehaviour {
        None,
        EndlessPingBody, // the ping answer never ends
        DripPingBody, // the ping answer arrives one byte at a time, slowly
        EndlessUploadAnswer, // the answer to an upload never ends
        EmptyDownload, // downloads answer 200 without a body
        GzipDownload, // downloads are gzip encoded whatever the client asked
    };

    int status = 200; // for every request
    int postStatus = 0; // for uploads only, when not 0
    QByteArray location; // with a 3xx status
    QByteArray retryAfter; // Retry-After header, when not empty
    Misbehaviour misbehaviour = None;
    int requests = 0;
    qint64 bytesReceived = 0;
    qint64 bytesSent = 0;
    QByteArray lastRequestHeaders;
    int requestsWithCookie = 0; // every answer sets a cookie; none may come back

    explicit TestHttpServer(QObject *parent = nullptr)
        : QObject(parent)
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    handle(socket);
                });
                connect(socket, &QTcpSocket::bytesWritten, this, [this](qint64 n) {
                    bytesSent += n;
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
                lastRequestHeaders = head;
                if (head.toLower().contains("\ncookie:")) {
                    ++requestsWithCookie;
                }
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
            const State done = st;
            st.bodyLeft = -1;
            respond(socket, done);
        }
    }

    // Keeps writing to the socket until it closes; at most a few MiB queued.
    void stream(QTcpSocket *socket, const QByteArray &piece, int intervalMs)
    {
        auto *timer = new QTimer(socket);
        QPointer<QTcpSocket> guard(socket);
        connect(timer, &QTimer::timeout, socket, [guard, piece] {
            if (guard && guard->state() == QAbstractSocket::ConnectedState && guard->bytesToWrite() < 4 * 1048576) {
                guard->write(piece);
            }
        });
        timer->start(intervalMs);
    }

    void respond(QTcpSocket *socket, const State &st)
    {
        ++requests;
        const QUrl url(QString::fromLatin1(st.path));
        const bool post = st.method == "POST";
        const bool download = !post && url.path().endsWith(QLatin1String("garbage.php"));
        const bool ping = !post && !download;
        const int code = post && postStatus != 0 ? postStatus : status;
        QByteArray extra = "Server-Timing: app;dur=1\r\nSet-Cookie: session=abc; Path=/\r\n";
        if (!location.isEmpty()) {
            extra += "Location: " + location + "\r\n";
        }
        if (!retryAfter.isEmpty()) {
            extra += "Retry-After: " + retryAfter + "\r\n";
        }

        if ((misbehaviour == EndlessPingBody && ping) || (misbehaviour == EndlessUploadAnswer && post)) {
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: 100000000000\r\n" + extra + "\r\n");
            stream(socket, QByteArray(1048576, 'x'), 20);
            return;
        }
        if (misbehaviour == DripPingBody && ping) {
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: 1000\r\n" + extra + "\r\n");
            stream(socket, "x", 1000);
            return;
        }

        QByteArray body;
        if (code == 200 && download && misbehaviour == GzipDownload) {
            // 1 MiB of zeros, gzip compressed to about 1 KiB.
            static const QByteArray gz = gzipZeros();
            body = gz;
            extra += "Content-Encoding: gzip\r\n";
        } else if (code == 200 && download && misbehaviour != EmptyDownload) {
            const int mib = QUrlQuery(url).queryItemValue(QStringLiteral("ckSize")).toInt();
            body = QByteArray(qint64(std::max(1, mib)) * qint64(1048576), 'x');
        }
        socket->write("HTTP/1.1 " + QByteArray::number(code) + (code == 200 ? " OK" : " Status") + "\r\nContent-Length: " + QByteArray::number(body.size())
                      + "\r\n" + extra + "\r\n" + body);
    }

    static QByteArray gzipZeros()
    {
        // qCompress gives zlib; wrap the raw deflate stream in a gzip header.
        const QByteArray zero(1048576, '\0');
        const QByteArray zlib = qCompress(zero, 9).mid(4); // drop Qt's length prefix
        const QByteArray deflate = zlib.mid(2, zlib.size() - 6); // drop zlib header and adler32
        QByteArray gz("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03", 10);
        gz += deflate;
        quint32 crc = 0xffffffffu;
        for (const char c : zero) {
            crc ^= quint8(c);
            for (int k = 0; k < 8; ++k) {
                crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
            }
        }
        crc = ~crc;
        const quint32 size = quint32(zero.size());
        for (int i = 0; i < 4; ++i) {
            gz += char((crc >> (8 * i)) & 0xff);
        }
        for (int i = 0; i < 4; ++i) {
            gz += char((size >> (8 * i)) & 0xff);
        }
        return gz;
    }

    // Destroyed after the server, whose sockets still report disconnecting.
    QHash<QTcpSocket *, State> m_state;
    QTcpServer m_server;
};
