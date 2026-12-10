#pragma once

#include <QObject>
#include <QVariant>
#include <QHash>

class SipLookup;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList libraries READ libraries NOTIFY librariesChanged)
    Q_PROPERTY(QVariantMap item READ item NOTIFY lookupChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY lookupChanged)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)

public:
    explicit Backend(const QString &storagePath = {}, QObject *parent = nullptr);

    QVariantList libraries() const { return m_libraries; }
    QVariantMap item() const { return m_item; }
    QString status() const { return m_status; }
    bool busy() const { return m_lookup != nullptr; }
    QStringList fonts() const;

    Q_INVOKABLE bool saveLibrary(const QVariantMap &library);
    Q_INVOKABLE bool saveTemplate(const QString &libraryId, const QVariantMap &label);
    Q_INVOKABLE bool cloneTemplate(const QString &libraryId, const QVariantMap &label);
    Q_INVOKABLE bool removeTemplate(const QString &libraryId, const QString &id);
    Q_INVOKABLE void lookup(const QString &libraryId, const QString &barcode);
    Q_INVOKABLE void clearItem();
    Q_INVOKABLE void demo();
    Q_INVOKABLE QVariantMap newTemplate() const;
    Q_INVOKABLE QVariantList matchingTemplates(const QVariantList &templates, const QVariantMap &item) const;
    Q_INVOKABLE QVariantList resolve(const QVariantMap &label, const QVariantMap &item) const;
    Q_INVOKABLE QVariantMap preview(const QVariantMap &label, const QVariantList &lines) const;
    Q_INVOKABLE bool printBatch(const QVariantList &jobs);

signals:
    void librariesChanged();
    void lookupChanged();
    void lookupFinished(const QVariantMap &item, const QString &error);
    void statusChanged();

private:
    bool commit(const QVariantList &libraries);
    void report(const QString &message);
    QString m_storagePath;
    QVariantList m_libraries;
    QVariantMap m_item;
    QHash<QString, QString> m_passwords;
    QString m_status;
    SipLookup *m_lookup = nullptr;
};
