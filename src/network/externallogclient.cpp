#include "network/externallogclient.h"

#include <QLoggingCategory>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>

namespace {
constexpr int kTransferTimeoutMs = 10000;
constexpr int kStallProbeMs = 10;
} // namespace

ExternalLogClient::ExternalLogClient(Category category, QObject *parent)
    : QObject(parent), m_category(category), m_network(this), m_stallProbe(new QTimer(this)) {
    m_stallProbe->setTimerType(Qt::PreciseTimer);
    m_stallProbe->setInterval(kStallProbeMs);
    connect(m_stallProbe, &QTimer::timeout, this, &ExternalLogClient::onStallProbe);
}

bool ExternalLogClient::nothingSent(QNetworkReply::NetworkError error) {
    switch (error) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::SslHandshakeFailedError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
        return true;
    default:
        return false;
    }
}

void ExternalLogClient::applyCommonRules(QNetworkRequest &request) {
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(kTransferTimeoutMs);
}

QNetworkReply *ExternalLogClient::get(const QNetworkRequest &request) {
    QElapsedTimer handOff;
    handOff.start();
    m_reply = m_network.get(request);
    qCDebug(m_category()) << "GET handed to Qt in" << handOff.nsecsElapsed() / 1000 << "us";
    return m_reply;
}

QNetworkReply *ExternalLogClient::post(const QNetworkRequest &request, const QByteArray &body) {
    QElapsedTimer handOff;
    handOff.start();
    m_reply = m_network.post(request, body);
    qCDebug(m_category()) << "POST handed to Qt in" << handOff.nsecsElapsed() / 1000 << "us";
    return m_reply;
}

QNetworkReply *ExternalLogClient::takeReply() {
    QNetworkReply *reply = m_reply;
    m_reply.clear();
    reply->deleteLater();
    return reply;
}

void ExternalLogClient::startStallProbe() {
    if (!m_category().isDebugEnabled())
        return;
    m_worstLagMs = 0;
    m_roundTrip.start();
    m_sinceProbe.start();
    m_stallProbe->start();
}

void ExternalLogClient::onStallProbe() {
    // How much later than asked this tick arrived: time the main thread spent on something else.
    const qint64 lag = m_sinceProbe.restart() - kStallProbeMs;
    m_worstLagMs = std::max(m_worstLagMs, lag);
}

void ExternalLogClient::finishStallProbe(const char *what) {
    if (!m_stallProbe->isActive())
        return;
    m_stallProbe->stop();
    qCDebug(m_category()) << what << "round trip" << m_roundTrip.elapsed()
                          << "ms; worst main-thread delay while waiting" << m_worstLagMs << "ms";
}
