// SPDX-License-Identifier: GPL-2.0
#ifndef CHECKCLOUDCONNECTION_H
#define CHECKCLOUDCONNECTION_H

#include <QObject>
#include <QList>
#include <QNetworkReply>
#include <QSsl>
#include <QString>
#include <set>
#include <string>

class CheckCloudConnection : public QObject {
	Q_OBJECT
public:
	CheckCloudConnection(QObject *parent = 0);
	bool checkServer();
private:
	QNetworkReply *reply;
	bool racing = false;
	std::set<std::string> triedHosts;
	bool nextServer();
	bool raceUsable() const;
	bool raceServer();
private
slots:
	void sslErrors(const QList<QSslError> &errorList);
};

#endif // CHECKCLOUDCONNECTION_H
