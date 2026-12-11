#pragma once

#include <QObject>
#include <QVariant>
#include <optional>

class SipLookup;
class CredentialStore;
class KohaApi;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString themeId READ themeId NOTIFY themeChanged)
    Q_PROPERTY(QVariantList themes READ themes CONSTANT)
    Q_PROPERTY(QVariantMap printSettings READ printSettings NOTIFY printSettingsChanged)
    Q_PROPERTY(QVariantMap sipSettings READ sipSettings NOTIFY sipSettingsChanged)
    Q_PROPERTY(QVariantList branches READ branches NOTIFY branchesChanged)
    Q_PROPERTY(QVariantMap item READ item NOTIFY lookupChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY lookupChanged)
    Q_PROPERTY(QString licenseText READ licenseText CONSTANT)
    Q_PROPERTY(QStringList fonts READ fonts CONSTANT)
    Q_PROPERTY(QStringList fieldColors READ fieldColors CONSTANT)
    Q_PROPERTY(QStringList skippedTitleWords READ skippedTitleWords NOTIFY skippedTitleWordsChanged)
    Q_PROPERTY(QStringList defaultSkippedTitleWords READ defaultSkippedTitleWords CONSTANT)

public:
    explicit Backend(const QString &storagePath = {}, QObject *parent = nullptr, CredentialStore *credentials = nullptr);

    QString themeId() const { return m_themeId; }
    QVariantList themes() const;
    QVariantMap printSettings() const { return m_printSettings; }
    QVariantMap sipSettings() const { return m_sipSettings; }
    QVariantList branches() const { return m_branches; }
    QVariantMap item() const { return m_item; }
    QString status() const { return m_status; }
    bool busy() const;
    QString licenseText() const;
    QStringList fonts() const;
    QStringList fieldColors() const;
    QStringList skippedTitleWords() const { return m_skippedTitleWords; }
    static QStringList defaultSkippedTitleWords();

    Q_INVOKABLE bool saveTheme(const QString &themeId);
    Q_INVOKABLE bool saveSkippedTitleWords(const QString &text);
    Q_INVOKABLE QString firstTitleWord(const QString &title, const QStringList &skippedWords) const;
    Q_INVOKABLE QStringList printerNames() const;
    Q_INVOKABLE bool savePrintSettings(double widthInches, double heightInches, const QString &printer,
                                       const QString &unit = QStringLiteral("in"));
    Q_INVOKABLE bool savePrintSettings(double widthInches, double heightInches, const QString &printer,
                                       const QString &unit, bool usePrinterMargins);
    Q_INVOKABLE bool savePrintSettings(double widthInches, double heightInches, const QString &printer,
                                       const QString &unit, bool usePrinterMargins, bool showWindowsPrintDialog);
    Q_INVOKABLE bool saveApiSettings(const QVariantMap &settings);
    Q_INVOKABLE bool saveSipSettings(const QVariantMap &settings);
    Q_INVOKABLE bool exportBranchConfig(const QUrl &url, const QStringList &branchIds);
    Q_INVOKABLE QVariantMap reviewBranchImport(const QUrl &url);
    Q_INVOKABLE bool applyBranchImport(const QVariantList &choices, bool importTitleWords = false);
    Q_INVOKABLE void cancelBranchImport();
    Q_INVOKABLE bool saveBranch(const QVariantMap &branch);
    Q_INVOKABLE bool removeBranch(const QString &branchId);
    Q_INVOKABLE bool saveTemplate(const QString &branchId, const QVariantMap &label);
    Q_INVOKABLE bool cloneTemplate(const QString &branchId, const QVariantMap &label);
    Q_INVOKABLE bool removeTemplate(const QString &branchId, const QString &id);
    Q_INVOKABLE void lookup(const QString &barcode);
    Q_INVOKABLE void clearItem();
    Q_INVOKABLE QVariantMap newTemplate() const;
    Q_INVOKABLE QVariantList matchingTemplates(const QVariantList &templates, const QVariantMap &item) const;
    Q_INVOKABLE QVariantList resolve(const QVariantMap &label, const QVariantMap &item) const;
    Q_INVOKABLE QVariantMap preview(const QVariantMap &label, const QVariantList &lines, bool colorFields) const;
    Q_INVOKABLE QVariantMap preview(const QVariantMap &label, const QVariantList &lines, bool colorFields, bool usePrinterMargins) const;
    Q_INVOKABLE bool printBatch(const QVariantList &jobs);

signals:
    void branchesChanged();
    void sipSettingsChanged();
    void printSettingsChanged();
    void themeChanged();
    void skippedTitleWordsChanged();
    void lookupChanged();
    void lookupFinished(const QVariantMap &item, const QString &error);
    void statusChanged();

private:
    bool commit(const QVariantList &branches, const QVariantMap &sipSettings, const QVariantMap &printSettings,
                const QString &themeId, const std::optional<QStringList> &skippedWords = std::nullopt);
    void report(const QString &message);
    QString validateTemplate(const QVariantMap &label) const;
    void completeLookup(const QVariantMap &item, const QString &message);
    QString firstWordForItem(const QVariantMap &item) const;
    QString m_storagePath;
    CredentialStore &m_credentials;
    QVariantList m_branches;
    struct ImportTemplate {
        QString branch;
        QVariantMap label;
        bool duplicate;
        bool canOverwrite;
    };
    std::optional<QVariantList> m_importSnapshot;
    QList<ImportTemplate> m_importTemplates;
    QStringList m_importEmptyBranches;
    std::optional<QStringList> m_importSkippedTitleWords;
    QStringList m_importTitleWordsSnapshot;
    QVariantMap m_item;
    QVariantMap m_sipSettings;
    QString m_themeId = "dracula";
    QStringList m_skippedTitleWords = defaultSkippedTitleWords();
    QVariantMap m_printSettings{{"widthInches", 1.25}, {"heightInches", 1.0}, {"printer", ""}, {"unit", "in"},
                                {"usePrinterMargins", true}, {"showWindowsPrintDialog", false}};
    QString m_password;
    bool m_passwordSet = false;
    QString m_status;
    KohaApi *m_api;
    SipLookup *m_lookup = nullptr;
};
