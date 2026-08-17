#ifndef SERVERIMPORTSERVICE_H
#define SERVERIMPORTSERVICE_H

#include <QObject>
#include <QQmlEngine>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

class ServerImportService : public QObject
{
    Q_OBJECT
    QML_SINGLETON
    QML_ELEMENT

    Q_PROPERTY(QString serverUrl READ serverUrl WRITE setServerUrl NOTIFY serverUrlChanged)
    Q_PROPERTY(QString password READ password WRITE setPassword NOTIFY passwordChanged)
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY loggedInChanged)
    Q_PROPERTY(bool loginPending READ loginPending NOTIFY loginPendingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

private:
    explicit ServerImportService(QObject *parent = nullptr);
    ~ServerImportService() override = default;

    ServerImportService(const ServerImportService &) = delete;
    ServerImportService &operator=(const ServerImportService &) = delete;

    static ServerImportService *s_instance;
    static QMutex s_mutex;
    static bool s_cpp_created;

    QNetworkAccessManager *m_network;
    QString m_serverUrl;
    QString m_password;
    QString m_lastError;
    bool m_loggedIn = false;
    bool m_loginPending = false;

    QString extractCsrfToken(const QString &html);
    void loadFromSettings();

public:
    static ServerImportService *instance();
    static ServerImportService *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);

    QString serverUrl() const { return m_serverUrl; }
    void setServerUrl(const QString &url);

    QString password() const { return m_password; }
    void setPassword(const QString &pwd);

    bool loggedIn() const { return m_loggedIn; }
    bool loginPending() const { return m_loginPending; }
    QString lastError() const { return m_lastError; }

    Q_INVOKABLE void login(const QString &url, const QString &password);
    Q_INVOKABLE void fetchGeozones();
    Q_INVOKABLE void uploadField(const QString &name, const QString &pointsJson);
    Q_INVOKABLE void uploadFullField(const QString &name, const QString &fullJson);
    Q_INVOKABLE void fetchFieldList();
    Q_INVOKABLE void downloadField(const QString &name);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void clearSavedCredentials();
    Q_INVOKABLE void tryAutoLogin();

signals:
    void serverUrlChanged();
    void passwordChanged();
    void loggedInChanged();
    void loginPendingChanged();
    void lastErrorChanged();
    void loginSuccess();
    void loginFailed(const QString &error);
    void geozonesReady(const QJsonArray &geozones);
    void fetchFailed(const QString &error);
    void uploadSuccess();
    void uploadFailed(const QString &error);
    void uploadFullFieldSuccess();
    void uploadFullFieldFailed(const QString &error);
    void fieldListReady(const QJsonArray &fields);
    void fieldDownloadReady(const QString &name, const QString &jsonData);
    void fieldDownloadFailed(const QString &error);
    void fieldImportReady(const QString &fieldName, const QJsonObject &geozone);

private slots:
    void onCsrfTokenReceived(QNetworkReply *reply);
    void onLoginFinished(QNetworkReply *reply);
    void onGeozonesFinished(QNetworkReply *reply);
    void onUploadFinished(QNetworkReply *reply);
    void onUploadFullFieldFinished(QNetworkReply *reply);
    void onFieldListFinished(QNetworkReply *reply);
    void onFieldDownloadFinished(QNetworkReply *reply);
};

#endif // SERVERIMPORTSERVICE_H
