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
// completes a TCP handshake first (see raceServers() below)
static const char *const cloudServers[] = { CLOUD_HOST_EU, CLOUD_HOST_US, CLOUD_HOST_E2, CLOUD_HOST_U2 };
#define CLOUD_PORT 443
#define RACE_TIMEOUT_MS 3000

// the server picked for this session; we keep using it until it fails or Subsurface restarts
static std::string sessionHost;

// our own madeup API to make sure we are talking to a Subsurface cloud server
#define TEAPOT "/make-latte?number-of-shots=3"
#define HTTP_I_AM_A_TEAPOT 418
#define MILK "Linus does not like non-fat milk"
/**
 * Check cloud reachability, trying the available fallback servers on failure.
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
// the race only makes sense if we talk directly to one of our own servers; a custom
// server or a proxy (which our raw sockets would bypass) means we use the configured host
bool CheckCloudConnection::raceUsable() const
{
	QUrl url(QString::fromStdString(prefs.cloud_base_url));
	bool known = false;
	for (const char *server: cloudServers)
		known |= url.host() == QString(server);
	if (!known)
		return false;
	for (const QNetworkProxy &proxy: QNetworkProxyFactory::proxyForQuery(QNetworkProxyQuery(url)))
		if (proxy.type() != QNetworkProxy::NoProxy)
			return false;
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
	if (racing) {
		// this server failed; race the others
		triedHosts.insert(QUrl(QString::fromStdString(prefs.cloud_base_url)).host().toStdString());
		sessionHost.clear();
		if (raceServer()) {
			git_storage_update_progress(qPrintable(tr("Trying different cloud server...")));
			return true;
		}
		report_info("failed to connect to any of the Subsurface cloud servers, giving up");
		return false;
	}
	// no race possible (custom server, proxy or no handshake completed): fixed order
	struct serverTried {
		const char *server;
		bool tried;
	};
	static struct serverTried fixedServers[] = {
		{ CLOUD_HOST_EU, false },
		{ CLOUD_HOST_US, false },
		{ CLOUD_HOST_E2, false },
		{ CLOUD_HOST_U2, false }
	};
	const char *server = nullptr;
	for (serverTried &item: fixedServers) {
		if (contains(prefs.cloud_base_url, item.server))
			item.tried = true;
		else if (item.tried == false)
			server = item.server;
	}
	if (server) {
		using namespace std::string_literals;
		std::string base_url = "https://"s + server + "/"s;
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
