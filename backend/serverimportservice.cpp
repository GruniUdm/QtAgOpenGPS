#include "serverimportservice.h"
#include <QCoreApplication>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QLoggingCategory>
#include <QSettings>
#include <QThread>
#include <QNetworkCookieJar>
#include <QJsonObject>
#include <QJsonDocument>
#include <QFile>
#include <QTextStream>
#include "classes/settingsmanager.h"

Q_LOGGING_CATEGORY(serverimport_log, "serverimport.qtagopengps")
#define QDEBUG qDebug(serverimport_log)

ServerImportService *ServerImportService::s_instance = nullptr;
QMutex ServerImportService::s_mutex;
bool ServerImportService::s_cpp_created = false;

ServerImportService::ServerImportService(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
    m_network->setCookieJar(new QNetworkCookieJar(this));
    loadFromSettings();
}

void ServerImportService::loadFromSettings()
{
    auto *s = SettingsManager::instance();
    m_serverUrl = s->serverImport_serverUrl();
    m_password = s->serverImport_password();

    // One-time migration from old QSettings group (ServerImport -> serverImport)
    if (m_serverUrl.isEmpty() && m_password.isEmpty()) {
        QSettings oldSettings;
        oldSettings.beginGroup("ServerImport");
        QString oldUrl = oldSettings.value("serverUrl", "").toString();
        QString oldEncoded = oldSettings.value("password", "").toString();
        oldSettings.endGroup();
        if (!oldUrl.isEmpty()) {
            m_serverUrl = oldUrl;
            s->setServerImport_serverUrl(oldUrl);
        }
        if (!oldEncoded.isEmpty()) {
            m_password = QString::fromUtf8(QByteArray::fromBase64(oldEncoded.toUtf8()));
            s->setServerImport_password(m_password);
        }
        // Clear old settings
        if (!oldUrl.isEmpty() || !oldEncoded.isEmpty()) {
            QSettings clearSettings;
            clearSettings.beginGroup("ServerImport");
            clearSettings.remove("");
            clearSettings.endGroup();
        }
    }
}

ServerImportService *ServerImportService::instance()
{
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new ServerImportService();
        s_cpp_created = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         s_instance, []() {
                             delete s_instance; s_instance = nullptr;
                         });
    }
    return s_instance;
}

ServerImportService *ServerImportService::create(QQmlEngine *qmlEngine, QJSEngine *jsEngine)
{
    Q_UNUSED(jsEngine)
    QMutexLocker locker(&s_mutex);
    if (!s_instance) {
        s_instance = new ServerImportService();
    } else if (s_cpp_created) {
        qmlEngine->setObjectOwnership(s_instance, QQmlEngine::CppOwnership);
    }
    return s_instance;
}

void ServerImportService::setServerUrl(const QString &url)
{
    if (m_serverUrl != url) {
        m_serverUrl = url;
        SettingsManager::instance()->setServerImport_serverUrl(url);
        emit serverUrlChanged();
    }
}

void ServerImportService::setPassword(const QString &pwd)
{
    if (m_password != pwd) {
        m_password = pwd;
        SettingsManager::instance()->setServerImport_password(pwd);
        emit passwordChanged();
    }
}

void ServerImportService::login(const QString &url, const QString &password)
{
    m_serverUrl = url;
    m_password = password;

    if (m_serverUrl.isEmpty()) {
        emit loginFailed("Server URL is empty");
        return;
    }

    QString baseUrl = m_serverUrl;
    if (!baseUrl.startsWith("http://") && !baseUrl.startsWith("https://"))
        baseUrl = "http://" + baseUrl;
    if (baseUrl.endsWith("/"))
        baseUrl.chop(1);

    m_serverUrl = baseUrl;
    m_loginPending = true;
    emit loginPendingChanged();

    QDEBUG << "Fetching CSRF token from" << m_serverUrl;

    // Step 1: GET the login page to obtain the CSRF token and session cookie
    QNetworkRequest getRequest(QUrl(m_serverUrl + "/login"));
    QNetworkReply *reply = m_network->get(getRequest);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onCsrfTokenReceived(reply);
    });
}

void ServerImportService::onCsrfTokenReceived(QNetworkReply *reply)
{
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_loginPending = false;
        emit loginPendingChanged();
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit loginFailed(m_lastError);
        return;
    }

    QString html = QString::fromUtf8(reply->readAll());
    QString csrfToken = extractCsrfToken(html);

    if (csrfToken.isEmpty()) {
        m_loginPending = false;
        emit loginPendingChanged();
        m_lastError = "Could not extract CSRF token from login page";
        emit lastErrorChanged();
        emit loginFailed(m_lastError);
        return;
    }

    QDEBUG << "CSRF token obtained, posting login";

    // Step 2: POST with password + CSRF token + session cookie
    QNetworkRequest postRequest(QUrl(m_serverUrl + "/login"));
    postRequest.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    postRequest.setRawHeader("Origin", m_serverUrl.toUtf8());
    postRequest.setRawHeader("Referer", (m_serverUrl + "/login").toUtf8());

    QUrlQuery postData;
    postData.addQueryItem("csrf_token", csrfToken);
    postData.addQueryItem("password", m_password);
    postData.addQueryItem("remember_me", "y");
    postData.addQueryItem("submit", "Sign In");

    QNetworkReply *postReply = m_network->post(postRequest, postData.toString(QUrl::FullyEncoded).toUtf8());
    connect(postReply, &QNetworkReply::finished, this, [this, postReply]() {
        onLoginFinished(postReply);
    });
}

QString ServerImportService::extractCsrfToken(const QString &html)
{
    // Extract csrf_token from: <input id="csrf_token" name="csrf_token" type="hidden" value="...">
    QRegularExpression re(R"(<input[^>]*name=["']csrf_token["'][^>]*value=["']([^"']+)["'])");
    QRegularExpressionMatch match = re.match(html);
    if (match.hasMatch())
        return match.captured(1);

    // Try alternative: value before name
    QRegularExpression re2(R"(<input[^>]*value=["']([^"']+)["'][^>]*name=["']csrf_token["'])");
    QRegularExpressionMatch match2 = re2.match(html);
    if (match2.hasMatch())
        return match2.captured(1);

    return {};
}

void ServerImportService::onLoginFinished(QNetworkReply *reply)
{
    reply->deleteLater();
    m_loginPending = false;
    emit loginPendingChanged();

    if (reply->error() != QNetworkReply::NoError) {
        m_loggedIn = false;
        emit loggedInChanged();
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit loginFailed(m_lastError);
        return;
    }

    QString responseStr = QString::fromUtf8(reply->readAll());
    QString finalUrl = reply->url().toString();

    QDEBUG << "Login final URL:" << finalUrl;

    // Failed login: still on /login page with error message
    if (reply->url().path().endsWith("/login") ||
        responseStr.contains("Invalid password", Qt::CaseInsensitive) ||
        responseStr.contains("csrf_token")) {
        m_loggedIn = false;
        emit loggedInChanged();
        m_lastError = "Invalid password";
        emit lastErrorChanged();
        emit loginFailed(m_lastError);
        return;
    }

    // Successful login: redirected away from /login
    m_loggedIn = true;
    // Persist credentials via SettingsManager
    SettingsManager::instance()->setServerImport_serverUrl(m_serverUrl);
    SettingsManager::instance()->setServerImport_password(m_password);
    emit loggedInChanged();
    emit loginSuccess();
}

void ServerImportService::uploadField(const QString &name, const QString &pointsJson)
{
    if (!m_loggedIn) {
        emit uploadFailed("Not logged in");
        return;
    }

    QString baseUrl = m_serverUrl;
    QDEBUG << "Uploading field to" << baseUrl + "/api/geozones";

    QJsonObject body;
    body["name"] = name;
    body["crop"] = "";
    body["points"] = QJsonDocument::fromJson(pointsJson.toUtf8()).array();

    QNetworkRequest request(QUrl(baseUrl + "/api/geozones"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Referer", (baseUrl + "/tractor_map").toUtf8());

    QNetworkReply *reply = m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onUploadFinished(reply);
    });
}

void ServerImportService::onUploadFinished(QNetworkReply *reply)
{
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit uploadFailed(m_lastError);
        return;
    }

    int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QDEBUG << "Upload response status:" << statusCode;

    if (statusCode == 200 || statusCode == 201 || statusCode == 302) {
        emit uploadSuccess();
    } else {
        QString responseBody = QString::fromUtf8(reply->readAll());
        m_lastError = QString("Upload failed with status %1: %2").arg(statusCode).arg(responseBody);
        emit lastErrorChanged();
        emit uploadFailed(m_lastError);
    }
}

void ServerImportService::fetchGeozones()
{
    if (!m_loggedIn) {
        emit fetchFailed("Not logged in");
        return;
    }

    QString baseUrl = m_serverUrl;
    QDEBUG << "Fetching geozones from" << baseUrl + "/api/geozones";

    QNetworkRequest request(QUrl(baseUrl + "/api/geozones"));
    request.setRawHeader("Referer", (baseUrl + "/tractor_map").toUtf8());

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onGeozonesFinished(reply);
    });
}

void ServerImportService::onGeozonesFinished(QNetworkReply *reply)
{
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit fetchFailed(m_lastError);
        return;
    }

    QByteArray data = reply->readAll();
    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        m_lastError = "JSON parse error: " + parseError.errorString();
        emit lastErrorChanged();
        emit fetchFailed(m_lastError);
        return;
    }

    if (!doc.isArray()) {
        m_lastError = "Expected JSON array from server";
        emit lastErrorChanged();
        emit fetchFailed(m_lastError);
        return;
    }

    QJsonArray geozones = doc.array();
    emit geozonesReady(geozones);
}

void ServerImportService::logout()
{
    m_loggedIn = false;
    m_password.clear();
    emit loggedInChanged();
}

void ServerImportService::clearSavedCredentials()
{
    auto *s = SettingsManager::instance();
    s->setServerImport_serverUrl("");
    s->setServerImport_password("");
    s->setServerImport_autoLogin(false);
    m_serverUrl.clear();
    m_password.clear();
    m_loggedIn = false;
    emit serverUrlChanged();
    emit loggedInChanged();
}

void ServerImportService::uploadFullField(const QString &name, const QString &fullJson)
{
    if (!m_loggedIn) {
        emit uploadFullFieldFailed("Not logged in");
        return;
    }

    QString baseUrl = m_serverUrl;
    QDEBUG << "Uploading full field to" << baseUrl + "/api/fields/import";

    // Parse the full JSON to wrap as needed, or just forward it
    QJsonDocument doc = QJsonDocument::fromJson(fullJson.toUtf8());
    if (!doc.isObject()) {
        emit uploadFullFieldFailed("Invalid JSON");
        return;
    }

    QNetworkRequest request(QUrl(baseUrl + "/api/fields/import"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Referer", (baseUrl + "/tractor_map").toUtf8());

    QNetworkReply *reply = m_network->post(request, fullJson.toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onUploadFullFieldFinished(reply);
    });
}

void ServerImportService::onUploadFullFieldFinished(QNetworkReply *reply)
{
    int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QDEBUG << "Upload full field response status:" << statusCode;

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit uploadFullFieldFailed(QString("Network error %1: %2").arg(statusCode).arg(m_lastError));
        reply->deleteLater();
        return;
    }

    if (statusCode == 200 || statusCode == 201) {
        emit uploadFullFieldSuccess();
    } else {
        QByteArray body = reply->readAll();
        QString bodyStr = QString::fromUtf8(body);
        // Log to file for debugging
        QFile log("/tmp/aog_upload_error.txt");
        if (log.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream l(&log);
            l.setLocale(QLocale::C);
            l << "UPLOAD ERROR status=" << statusCode << " body=" << bodyStr.left(500) << "\n";
        }
        m_lastError = QString("Upload failed with status %1: %2").arg(statusCode).arg(bodyStr);
        emit lastErrorChanged();
        emit uploadFullFieldFailed(m_lastError);
    }
    reply->deleteLater();
}

void ServerImportService::fetchFieldList()
{
    if (!m_loggedIn) {
        emit fetchFailed("Not logged in");
        return;
    }

    QString baseUrl = m_serverUrl;
    QDEBUG << "Fetching field list from" << baseUrl + "/api/fields/list";

    QNetworkRequest request(QUrl(baseUrl + "/api/fields/list"));
    request.setRawHeader("Referer", (baseUrl + "/tractor_map").toUtf8());

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onFieldListFinished(reply);
    });
}

void ServerImportService::onFieldListFinished(QNetworkReply *reply)
{
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit fetchFailed(m_lastError);
        return;
    }

    QByteArray data = reply->readAll();
    QJsonParseError parseError;
    QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);

    if (parseError.error != QJsonParseError::NoError) {
        m_lastError = "JSON parse error: " + parseError.errorString();
        emit lastErrorChanged();
        emit fetchFailed(m_lastError);
        return;
    }

    if (!doc.isArray()) {
        m_lastError = "Expected JSON array from server";
        emit lastErrorChanged();
        emit fetchFailed(m_lastError);
        return;
    }

    emit fieldListReady(doc.array());
}

void ServerImportService::downloadField(const QString &name)
{
    if (!m_loggedIn) {
        emit fieldDownloadFailed("Not logged in");
        return;
    }

    QString baseUrl = m_serverUrl;
    QDEBUG << "Downloading field from" << baseUrl + "/api/fields/" + name + "/export";

    QUrl url(baseUrl + "/api/fields/" + QUrl::toPercentEncoding(name) + "/export");
    QNetworkRequest request(url);
    request.setRawHeader("Referer", (baseUrl + "/tractor_map").toUtf8());

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onFieldDownloadFinished(reply);
    });
}

void ServerImportService::onFieldDownloadFinished(QNetworkReply *reply)
{
    reply->deleteLater();

    int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QDEBUG << "Download field response status:" << statusCode;

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = reply->errorString();
        emit lastErrorChanged();
        emit fieldDownloadFailed(QString("Network error %1: %2").arg(statusCode).arg(m_lastError));
        return;
    }

    if (statusCode != 200) {
        QString body = QString::fromUtf8(reply->readAll());
        m_lastError = QString("Server returned status %1: %2").arg(statusCode).arg(body);
        emit lastErrorChanged();
        emit fieldDownloadFailed(m_lastError);
        return;
    }

    QByteArray data = reply->readAll();
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isObject()) {
        m_lastError = "Invalid JSON from server";
        emit lastErrorChanged();
        emit fieldDownloadFailed(m_lastError);
        return;
    }

    QString name = doc.object()["name"].toString();
    QDEBUG << "Downloaded field:" << name << "size:" << data.size() << "bytes";
    emit fieldDownloadReady(name, QString::fromUtf8(data));
}

void ServerImportService::tryAutoLogin()
{
    if (m_loggedIn || m_loginPending)
        return;

    auto *s = SettingsManager::instance();
    if (!s->serverImport_autoLogin())
        return;

    loadFromSettings();
    if (m_serverUrl.isEmpty() || m_password.isEmpty())
        return;

    QDEBUG << "Auto-login at startup";
    login(m_serverUrl, m_password);
}
