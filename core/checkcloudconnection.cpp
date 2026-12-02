// SPDX-License-Identifier: GPL-2.0
#include <QObject>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QEventLoop>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QUrl>

#include "pref.h"
#include "qthelper.h"
#include "git-access.h"
#include "errorhelper.h"
#include "core/format.h"
#include "core/subsurface-string.h"
#include "core/membuffer.h"

#include "checkcloudconnection.h"
#include "cloudserverrace.h"

CheckCloudConnection::CheckCloudConnection(QObject *parent) :
	QObject(parent),
	reply(0)
{
}

// the servers are fully replicated, so any of them will do; we pick the one that
// completes a TCP handshake first (see raceCloudServers())
static const char *const cloudServers[] = { CLOUD_HOST_EU, CLOUD_HOST_US, CLOUD_HOST_E2, CLOUD_HOST_U2 };
#define CLOUD_PORT 443
#define RACE_TIMEOUT_MS 3000

// the server picked by the race for this session; we keep using it (without racing again)
// until it fails the connection check or Subsurface restarts
static std::string sessionHost;

// our own madeup API to make sure we are talking to a Subsurface cloud server
#define TEAPOT "/make-latte?number-of-shots=3"
#define HTTP_I_AM_A_TEAPOT 418
#define MILK "Linus does not like non-fat milk"
/**
 * Check cloud reachability, trying the available fallback servers on failure.
 *
 * Which server we talk to:
 * - When cloud_base_url names one of our cloud servers and no proxy applies to any of
 *   them, the servers race (TCP connect, see raceCloudServers()) on the first check of a
 *   session and the winner is cached and used without racing again. If the cached or
 *   winning server fails the check, it is excluded and the others race again.
 * - With a custom server, or if a proxy applies to any cloud server (our raw race
 *   sockets would bypass it), there is no race and nothing is cached: the configured
 *   server is tried first, followed by the others in fixed order.
 * - If a race has no winner, the untried servers are tried in fixed order as well.
 * Servers that failed the check during this call are never tried again.
 *
 * @return true for the expected HTTP 418 response and body; otherwise false,
 *         enabling git_local_only when server selection is exhausted.
 */
bool CheckCloudConnection::checkServer()
{
	if (verbose)
		report_info("Checking cloud connection...");

	triedHosts.clear();
	racing = raceUsable();
	if (racing) {
		if (!sessionHost.empty()) {
			prefs.cloud_base_url = "https://" + sessionHost + "/";
		} else if (!raceServer()) {
			// nobody won the race; use the configured server and the fixed fallback order
			racing = false;
		}
	}

	QEventLoop loop;
	QNetworkAccessManager *mgr = new QNetworkAccessManager();
	do {
		QNetworkRequest request;
		request.setRawHeader("Accept", "text/plain");
		request.setRawHeader("User-Agent", getUserAgent().toUtf8());
		request.setUrl(QString::fromStdString(prefs.cloud_base_url) + TEAPOT);
		reply = mgr->get(request);
		QTimer timer;
		timer.setSingleShot(true);
		connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
		connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
		connect(reply, &QNetworkReply::sslErrors, this, &CheckCloudConnection::sslErrors);
		for (int seconds = 1; seconds <= prefs.cloud_timeout; seconds++) {
			timer.start(1000); // wait the given number of seconds (default 5)
			loop.exec();
			if (timer.isActive()) {
				// didn't time out, did we get the right response?
				timer.stop();
				if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == HTTP_I_AM_A_TEAPOT &&
						reply->readAll() == QByteArray(MILK)) {
					reply->deleteLater();
					mgr->deleteLater();
					if (racing) // remember the server for the rest of the session
						sessionHost = QUrl(QString::fromStdString(prefs.cloud_base_url)).host().toStdString();
					if (verbose)
						qWarning() << "Cloud storage: successfully checked connection to cloud server";
					return true;
				}
				// A failed reply will not emit finished again.
				break;
			} else if (seconds < prefs.cloud_timeout) {
				QString text = tr("Waiting for cloud connection (%n second(s) passed)", "", seconds);
				git_storage_update_progress(qPrintable(text));
			} else {
				disconnect(reply, SIGNAL(finished()), &loop, SLOT(quit()));
				reply->abort();
			}
		}
		if (verbose)
			report_info("connection test to cloud server %s failed %d %s %d %s", prefs.cloud_base_url.c_str(),
				    static_cast<int>(reply->error()), qPrintable(reply->errorString()),
				    reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
				    qPrintable(reply->readAll()));
	} while (nextServer());
	// if none of the servers was reachable, update the user and switch to git_local_only
	git_storage_update_progress(qPrintable(tr("Cloud connection failed")));
	git_local_only = true;
	reply->deleteLater();
	mgr->deleteLater();
	if (verbose)
		qWarning() << "Cloud storage: unable to connect to cloud server";
	return false;
}

void CheckCloudConnection::sslErrors(const QList<QSslError> &errorList)
{
	report_info("Received error response trying to set up https connection with cloud storage backend:");
	for (QSslError err: errorList)
		report_info("%s", qPrintable(err.errorString()));
}

// AI-generated (Claude)
// the race only makes sense if we talk directly to one of our own servers; a custom server
// means we use the configured host. The race probes every cloud server with a raw socket
// that bypasses proxies, so a proxy for any of them rules out racing for all of them.
bool CheckCloudConnection::raceUsable() const
{
	bool known = false;
	QString configured = QUrl(QString::fromStdString(prefs.cloud_base_url)).host();
	for (const char *server: cloudServers)
		known |= configured == QString(server);
	if (!known)
		return false;
	for (const char *server: cloudServers) {
		QUrl url(QString("https://") + server + "/");
		for (const QNetworkProxy &proxy: QNetworkProxyFactory::proxyForQuery(QNetworkProxyQuery(url)))
			if (proxy.type() != QNetworkProxy::NoProxy)
				return false;
	}
	return true;
}

// race the servers we haven't tried yet and make the winner our cloud_base_url
bool CheckCloudConnection::raceServer()
{
	QList<CloudServerCandidate> candidates;
	for (const char *server: cloudServers)
		if (triedHosts.find(server) == triedHosts.end())
			candidates.push_back({ QString(server), CLOUD_PORT });
	if (candidates.isEmpty())
		return false;
	git_storage_update_progress(qPrintable(tr("Selecting cloud server...")));
	int timeout = std::min(RACE_TIMEOUT_MS, std::max(prefs.cloud_timeout, 1) * 1000);
	QString winner = raceCloudServers(candidates, timeout);
	if (winner.isEmpty()) {
		if (verbose)
			report_info("no cloud server completed a connection within %d ms", timeout);
		return false;
	}
	if (verbose)
		report_info("cloud server %s won the connection race", qPrintable(winner));
	prefs.cloud_base_url = "https://" + winner.toStdString() + "/";
	return true;
}

bool CheckCloudConnection::nextServer()
{
	// this server failed; never use it again during this check
	triedHosts.insert(QUrl(QString::fromStdString(prefs.cloud_base_url)).host().toStdString());
	sessionHost.clear();
	if (racing) {
		if (raceServer()) {
			git_storage_update_progress(qPrintable(tr("Trying different cloud server...")));
			return true;
		}
		// nobody won this race, but that doesn't mean the others are down (the race gives up
		// sooner than the connection check does), so try them in fixed order
		racing = false;
	}
	for (const char *server: cloudServers) {
		if (triedHosts.find(server) != triedHosts.end())
			continue;
		std::string base_url = std::string("https://") + server + "/";
		report_info("failed to connect to %s next server to try: %s", prefs.cloud_base_url.c_str(), base_url.c_str());
		prefs.cloud_base_url = std::move(base_url);
		git_storage_update_progress(qPrintable(tr("Trying different cloud server...")));
		return true;
	}
	report_info("failed to connect to any of the Subsurface cloud servers, giving up");
	return false;
}

// helper to be used from C code
bool canReachCloudServer(struct git_info *info)
{
	if (verbose)
		qWarning() << "Cloud storage: checking connection to cloud server" << info->url.c_str();
	bool connection = CheckCloudConnection().checkServer();
	if (info->url.find(prefs.cloud_base_url) == std::string::npos) {
		// we switched the cloud URL - likely because we couldn't reach the server passed in
		// the strstr with the offset is designed so we match the right component in the name;
		// the cloud_base_url ends with a '/', so we need the text starting at "git/..."
		size_t pos = info->url.find("org/git/");
		if (pos != std::string::npos) {
			info->url = format_string_std("%s%s", prefs.cloud_base_url.c_str(), info->url.c_str() + pos + 4);
			if (verbose)
				report_info("updating remote to: %s", info->url.c_str());
		}
	}
	return connection;
}
