// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef CLOUDSERVERRACE_H
#define CLOUDSERVERRACE_H

#include <QList>
#include <QString>

/** A host and port taking part in the connection race. */
struct CloudServerCandidate {
	QString host;
	quint16 port;
};

/**
 * Race plain TCP connects to the candidates and return the host whose handshake
 * completed first. All names are resolved up front (in parallel) so DNS time
 * does not count against any server; every resolved address (IPv4 and IPv6) takes
 * part. Unfinished connections are aborted as soon as there is a winner.
 * Returns an empty string if no connection could be established within timeoutMs.
 * Runs a nested event loop, so it must be called from a thread with Qt event dispatch.
 */
QString raceCloudServers(const QList<CloudServerCandidate> &candidates, int timeoutMs);

#endif
