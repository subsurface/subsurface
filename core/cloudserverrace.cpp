// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "cloudserverrace.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostInfo>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <QTimer>
#include <memory>
#include <vector>

QString raceCloudServers(const QList<CloudServerCandidate> &candidates, int timeoutMs)
{
	if (candidates.isEmpty())
		return QString();
	QElapsedTimer elapsed;
	elapsed.start();
	QEventLoop loop;
	// run the event loop until somebody calls loop.quit() or the time is up
	auto runFor = [&loop](int ms) {
		if (ms <= 0)
			return;
		QTimer timer;
		timer.setSingleShot(true);
		QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
		timer.start(ms);
		loop.exec();
	};

	// Phase 1: resolve all names. No connection is started before this is done, so the time
	// DNS takes for a host never gives another host a head start. Waiting is bounded to half
	// of the time we have; whatever hasn't resolved by then doesn't take part.
	struct Resolved {
		CloudServerCandidate candidate;
		QList<QHostAddress> addresses;
	};
	std::vector<Resolved> resolved;
	int pendingLookups = candidates.size();
	bool lookupsOpen = true;
	// 'loop' is the context object, so a lookup that returns after we are done is dropped
	for (const CloudServerCandidate &candidate: candidates) {
		QHostInfo::lookupHost(candidate.host, &loop, [&, candidate](const QHostInfo &info) {
			if (!lookupsOpen)
				return;
			if (info.error() == QHostInfo::NoError && !info.addresses().isEmpty())
				resolved.push_back({ candidate, info.addresses() });
			if (--pendingLookups == 0)
				loop.quit();
		});
	}
	runFor(timeoutMs / 2);
	lookupsOpen = false;

	// Phase 2: set up a socket for every address of every host (IPv4 and IPv6), then start
	// all of the connections together. The number of pending sockets is complete before the
	// first connection starts, so an early failure can't end the race while others are queued.
	QString winner;
	int pendingSockets = 0;
	struct Attempt {
		QTcpSocket *socket;
		QHostAddress address;
		quint16 port;
	};
	std::vector<std::unique_ptr<QTcpSocket>> sockets;
	std::vector<Attempt> attempts;
	for (const Resolved &r: resolved) {
		for (const QHostAddress &address: r.addresses) {
			sockets.push_back(std::make_unique<QTcpSocket>());
			QTcpSocket *socket = sockets.back().get();
			socket->setProxy(QNetworkProxy::NoProxy);
			++pendingSockets;
			QObject::connect(socket, &QTcpSocket::connected, &loop, [&, host = r.candidate.host, socket]() {
				// some platforms (seen on macOS) emit connected() for a refused connection
				// just before the error; those sockets have no peer, so they don't count
				if (socket->peerPort() == 0)
					return;
				if (winner.isEmpty()) {
					winner = host;
					loop.quit();
				}
			});
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
			QObject::connect(socket, &QAbstractSocket::errorOccurred, &loop, [&]() {
#else
			QObject::connect(socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error), &loop, [&]() {
#endif
				if (--pendingSockets == 0)
					loop.quit();
			});
			attempts.push_back({ socket, address, r.candidate.port });
		}
	}
	for (const Attempt &attempt: attempts)
		attempt.socket->connectToHost(attempt.address, attempt.port);
	// an error reported while connectToHost() was running can't be waited for any more
	if (pendingSockets > 0 && winner.isEmpty())
		runFor(timeoutMs - static_cast<int>(elapsed.elapsed()));

	// close everything right away; the sockets that are still connecting never finished a handshake
	for (auto &socket: sockets)
		socket->abort();
	return winner;
}
