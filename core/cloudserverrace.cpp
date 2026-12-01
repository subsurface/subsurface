// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "cloudserverrace.h"

#include <QEventLoop>
#include <QHostInfo>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <QTimer>
#include <memory>
#include <vector>

QString raceCloudServers(const QList<CloudServerCandidate> &candidates, int timeoutMs)
{
	QEventLoop loop;
	QTimer timeout;
	timeout.setSingleShot(true);
	QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);

	QString winner;
	int pendingLookups = candidates.size();
	int pendingSockets = 0;
	std::vector<std::unique_ptr<QTcpSocket>> sockets;

	// nothing left that could still complete a connection
	auto checkDone = [&]() {
		if (pendingLookups == 0 && pendingSockets == 0)
			loop.quit();
	};
	// 'loop' is the context object, so a lookup that returns after we are done is dropped
	for (const CloudServerCandidate &candidate: candidates) {
		QHostInfo::lookupHost(candidate.host, &loop, [&, candidate](const QHostInfo &info) {
			--pendingLookups;
			if (info.error() == QHostInfo::NoError && winner.isEmpty()) {
				// try every address (IPv4 and IPv6); the host's time is that of its fastest address
				for (const QHostAddress &address: info.addresses()) {
					sockets.push_back(std::make_unique<QTcpSocket>());
					QTcpSocket *socket = sockets.back().get();
					socket->setProxy(QNetworkProxy::NoProxy);
					++pendingSockets;
					QObject::connect(socket, &QTcpSocket::connected, &loop, [&, candidate, socket]() {
						// some platforms (seen on macOS) emit connected() for a refused connection
						// just before the error; those sockets have no peer, so they don't count
						if (socket->peerPort() == 0)
							return;
						if (winner.isEmpty()) {
							winner = candidate.host;
							loop.quit();
						}
					});
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
					QObject::connect(socket, &QAbstractSocket::errorOccurred, &loop, [&]() {
#else
					QObject::connect(socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error), &loop, [&]() {
#endif
						--pendingSockets;
						checkDone();
					});
					socket->connectToHost(address, candidate.port);
				}
			}
			checkDone();
		});
	}
	if (!candidates.isEmpty()) {
		timeout.start(timeoutMs);
		loop.exec();
	}
	// close everything right away; the sockets that are still connecting never finished a handshake
	for (auto &socket: sockets)
		socket->abort();
	return winner;
}
