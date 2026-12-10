#pragma once

#include <QObject>
#include <QVariant>

class SipLookup;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap sipSettings READ sipSettings NOTIFY sipSettingsChanged)
    Q_PROPERTY(QVariantList branches READ branches NOTIFY branchesChanged)
    Q_PROPERTY(QVariantMap item READ item NOTIFY lookupChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY lookupChanged)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)

public:
    explicit Backend(const QString &storagePath = {}, QObject *parent = nullptr);

    QVariantMap sipSettings() const { return m_sipSettings; }
    QVariantList branches() const { return m_branches; }
    QVariantMap item() const { return m_item; }
    QString status() const { return m_status; }
    bool busy() const { return m_lookup != nullptr; }
    QStringList fonts() const;

    Q_INVOKABLE bool saveSipSettings(const QVariantMap &settings);
    Q_INVOKABLE bool saveBranch(const QVariantMap &branch);
    Q_INVOKABLE bool removeBranch(const QString &branchId);
    Q_INVOKABLE bool saveTemplate(const QString &branchId, const QVariantMap &label);
    Q_INVOKABLE bool cloneTemplate(const QString &branchId, const QVariantMap &label);
    Q_INVOKABLE bool removeTemplate(const QString &branchId, const QString &id);
    Q_INVOKABLE void lookup(const QString &branchId, const QString &barcode);
    Q_INVOKABLE void clearItem();
    Q_INVOKABLE void demo();
    Q_INVOKABLE QVariantMap newTemplate() const;
    Q_INVOKABLE QVariantList matchingTemplates(const QVariantList &templates, const QVariantMap &item) const;
    Q_INVOKABLE QVariantList resolve(const QVariantMap &label, const QVariantMap &item) const;
    Q_INVOKABLE QVariantMap preview(const QVariantMap &label, const QVariantList &lines) const;
    Q_INVOKABLE bool printBatch(const QVariantList &jobs);

signals:
    void branchesChanged();
    void sipSettingsChanged();
    void lookupChanged();
    void lookupFinished(const QVariantMap &item, const QString &error);
    void statusChanged();

private:
    bool commit(const QVariantList &branches, const QVariantMap &sipSettings);
    void report(const QString &message);
    QString m_storagePath;
    QVariantList m_branches;
    QVariantMap m_item;
    QVariantMap m_sipSettings;
    QString m_password;
    bool m_passwordSet = false;
    QString m_status;
    SipLookup *m_lookup = nullptr;
};
