#include <QDir>
#include <QApplication>
#include <QFontDatabase>
#include <QImage>
#include <cmath>
#include <QJSValue>
#include <QPrintDialog>
#include <QPrinter>
#include <QTcpServer>
#include <QTcpSocket>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtMath>
#include <QtTest>

#include "backend.h"
#include "credentials.h"
#include "releaseupdates.h"
#include "theme.h"
#include "translator.h"
#include "windowsprint.h"

namespace {

class MemoryCredentials final : public CredentialStore {
public:
    std::optional<QString> read(const QString &account) override {
        if (!passwords.contains(account))
            return std::nullopt;
        return passwords.value(account);
    }

    bool write(const QString &account, const QString &password) override {
        passwords.insert(account, password);
        return true;
    }

private:
    QMap<QString, QString> passwords;
};


bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

void respondToReleaseCheck(QTcpServer &server, const QByteArray &body, const QByteArray &status = "200 OK") {
    QTRY_VERIFY(server.hasPendingConnections());
    auto *socket = server.nextPendingConnection();
    QByteArray request;
    QTRY_VERIFY(([&] {
        request += socket->readAll();
        return request.endsWith("\r\n\r\n");
    })());
    QVERIFY(request.startsWith("GET /repos/Ampleforth/Chiroprinter/releases/latest "));
    QVERIFY(!request.toLower().contains("\r\nauthorization:"));
    socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: "
                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->disconnectFromHost();
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class SpineLabelTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Fusion"); }

    void checksForNewReleases() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        ReleaseUpdates updates(QUrl(QString("http://127.0.0.1:%1/repos/Ampleforth/Chiroprinter/releases/latest")
                                       .arg(server.serverPort())));
        updates.check();
        QVERIFY(updates.checking());
        respondToReleaseCheck(server, "{\"tag_name\":\"v999.10.0\",\"html_url\":\"https://example.invalid/other-project\"}");
        QTRY_VERIFY(!updates.checking());
        QCOMPARE(updates.latestVersion(), QString("999.10.0"));
        QCOMPARE(updates.releaseUrl(), QUrl("https://github.com/Ampleforth/Chiroprinter/releases/tag/v999.10.0"));

        for (const QByteArray &tag : {updates.version().toUtf8(), QByteArray("v0.0.0")}) {
            updates.check();
            respondToReleaseCheck(server, "{\"tag_name\":\"" + tag + "\"}");
            QTRY_VERIFY(!updates.checking());
            QVERIFY(updates.releaseUrl().isEmpty());
            QCOMPARE(updates.status(), QString("Chiroprinter is up to date."));
        }

        updates.check();
        respondToReleaseCheck(server, "{\"tag_name\":\"v999.10.0-beta.1\",\"prerelease\":true}");
        QTRY_VERIFY(!updates.checking());
        QVERIFY(updates.releaseUrl().isEmpty());

        updates.check();
        respondToReleaseCheck(server, "{}", "404 Not Found");
        QTRY_VERIFY(!updates.checking());
        QVERIFY(updates.releaseUrl().isEmpty());
        QCOMPARE(updates.status(), QString("No public release was found on GitHub."));

        updates.check();
        respondToReleaseCheck(server, "{}");
        QTRY_VERIFY(!updates.checking());
        QVERIFY(updates.releaseUrl().isEmpty());
        QCOMPARE(updates.status(), QString("GitHub returned an unrecognized release version."));
    }

    void themeColorsHaveContrast() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("settings.json"));
        const auto lightness = [](const QColor &color) {
            const auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
            return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
        };
        const auto ratio = [&](const QColor &a, const QColor &b) {
            const auto x = lightness(a), y = lightness(b);
            return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
        };
        for (const auto &value : backend.themes()) {
            const auto theme = value.toMap();
            const auto color = [&](const char *key) { return theme.value(key).value<QColor>(); };
            for (const auto *surface : {"background", "surface", "header", "grid"}) {
                for (const auto *ink : {"text", "secondary", "accent", "edit", "copy", "remove"})
                    QVERIFY2(ratio(color(ink), color(surface)) >= 4.5, ink);
                QVERIFY(ratio(color("outline"), color(surface)) >= 3.0);
            }
            QVERIFY(ratio(color("highlightText"), color("accent")) >= 4.5);
            const auto fields = theme.value("fields").toStringList();
            QCOMPARE(fields.size(), 8);
            for (const auto &field : fields)
                QVERIFY(ratio(QColor(field), color("background")) >= 4.5);
            const QColor operatorInk(color("ruleOperator").name());
            QVERIFY(ratio(operatorInk, color("background")) >= 7.0);
            QVERIFY(ratio(operatorInk, color("surface")) >= 7.0);
        }
    }

    void looksUpKohaItem() {
        QTemporaryDir dir;
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        MemoryCredentials credentials;
        Backend backend(dir.filePath("libraries.json"), nullptr, &credentials);
        QVERIFY(backend.saveBranch({{"name", "Main"}}));
        QVERIFY(backend.saveBranch({{"name", "East"}}));
        QVERIFY(backend.saveSipSettings({{"host", "127.0.0.1"}, {"port", server.serverPort()},
                                         {"institution", "MAIN"}, {"username", "test-user"}, {"password", "test-password"}}));
        Backend active(dir.filePath("libraries.json"), nullptr, &credentials);
        auto run = [&](const QString &barcode, const QByteArray &reply) {
            active.lookup(barcode);
            QTRY_VERIFY(active.busy());
            QTRY_VERIFY(server.hasPendingConnections());
            auto *socket = server.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable() >= 33);
            QCOMPARE(socket->readAll(), QByteArray("9300CNtest-user|COtest-password|\r"));
            socket->write("941\r");
            QTRY_VERIFY(socket->bytesAvailable() >= 32);
            const auto request = socket->readAll();
            QVERIFY(request.startsWith("17"));
            QVERIFY(request.endsWith("AOMAIN|AB" + barcode.toUtf8() + "|AC|\r"));
            socket->write(reply.left(21));
            QTRY_COMPARE(socket->bytesToWrite(), 0);
            QVERIFY(active.busy());
            socket->write(reply.mid(21));
            QTRY_VERIFY(!active.busy());
            socket->deleteLater();
        };
        run("000123", "1803010120261210    120000AB123|AJLe caf\xc3\xa9|AQMAIN|CRADULT|ZC641.5 ADA|\r");
        QCOMPARE(active.item().value("AB").toString(), QString("123"));
        QCOMPARE(active.item().value("AJ").toString(), QString::fromUtf8("Le caf\xc3\xa9"));
        QCOMPARE(active.item().value("ZC").toString(), QString("641.5 ADA"));
        run("000124", "1801010120261210    120000AB000124|AJ|\r");
        QVERIFY(active.item().isEmpty());
        QCOMPARE(active.status(), QString("Koha could not find this barcode."));
    }

    void looksUpApiItemAndMarcFields() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        const auto path = dir.filePath("libraries.json");
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const auto url = QString("http://127.0.0.1:%1/").arg(server.serverPort());
        Backend setup(path, nullptr, &credentials);
        QVERIFY(setup.saveBranch({{"name", "Main"}}));
        QVERIFY(setup.saveApiSettings({{"url", url}, {"clientId", "demo+id"}, {"secret", "demo&secret"}}));
        Backend backend(path, nullptr, &credentials);
        const auto branchId = backend.branches().first().toMap().value("id").toString();
        backend.lookup("001+2");
        auto respond = [&](const QByteArray &start, const QByteArray &required, const QByteArray &body, const QByteArray &type,
                           const QByteArray &status = "200 OK") {
            QTRY_VERIFY(server.hasPendingConnections());
            auto *socket = server.nextPendingConnection();
            QByteArray request;
            QTRY_VERIFY(([&] {
                request += socket->readAll();
                return request.contains(required);
            })());
            QVERIFY2(request.startsWith(start), request);
            socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Type: " + type
                          + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        };
        respond("POST /api/v1/oauth/token ", "client_secret=demo%26secret",
                "{\"access_token\":\"mock-token\",\"expires_in\":300}", "application/json");
        respond("GET /api/v1/items?external_id=001%2B2&_match=exact", "Bearer mock-token",
                "[{\"external_id\":\"001+2\",\"biblio_id\":17,\"callnumber\":\"641.5 ADA\",\"location\":\"NONFICTION\",\n"
                "                    \"collection_code\":\"BOOK\",\"effective_item_type_id\":\"BK\",\"copy_number\":\"2\",\n"
                "                    \"biblio\":{\"title\":\"The kitchen guide\"}}]", "application/json");
        respond("GET /api/v1/biblios/17 ", "application/marcxml+xml", "\n"
                "          <record xmlns=\"http://www.loc.gov/MARC21/slim\">\n"
                "            <datafield tag=\"100\"><subfield code=\"a\">Adams, Beatrice</subfield></datafield>\n"
                "            <datafield tag=\"245\"><subfield code=\"a\">The kitchen guide /</subfield></datafield>\n"
                "            <datafield tag=\"264\" ind2=\"1\"><subfield code=\"c\">[2022]</subfield></datafield>\n"
                "            <datafield tag=\"490\"><subfield code=\"a\">Cookery guides ;</subfield><subfield code=\"v\">3</subfield></datafield>\n"
                "            <datafield tag=\"526\"><subfield code=\"a\">Reading Counts</subfield><subfield code=\"c\">9.3</subfield></datafield>\n"
                "            <datafield tag=\"526\"><subfield code=\"a\">Accelerated Reader AR</subfield><subfield code=\"c\">4.2</subfield><subfield code=\"d\">1</subfield></datafield>\n"
                "            <datafield tag=\"600\"><subfield code=\"a\">Cook, James,</subfield></datafield>\n"
                "          </record>", "application/marcxml+xml");
        QTRY_VERIFY(!backend.busy());
        const auto item = backend.item();
        QCOMPARE(item.value("LOCATION").toString(), QString("NONFICTION"));
        QCOMPARE(item.value("TYPE").toString(), QString("BK"));
        QCOMPARE(item.value("AUTHOR").toString(), QString("Adams, Beatrice"));
        QCOMPARE(item.value("AUTHOR.cutter").toString(), QString("ADA"));
        QCOMPARE(item.value("AUTHOR.initial").toString(), QString("B"));
        QCOMPARE(item.value("TITLE.first").toString(), QString("kitchen"));
        QCOMPARE(item.value("SERIES.volume").toString(), QString("3"));
        QCOMPARE(item.value("SUBJECT.cutter").toString(), QString("COO"));
        QCOMPARE(item.value("AR.level").toString(), QString("4.2"));
        QCOMPARE(item.value("AR.points").toString(), QString("1"));
        QCOMPARE(item.value("YEAR").toString(), QString("2022"));
        QCOMPARE(item.value("ITEM.copy_number").toString(), QString("2"));
        auto label = backend.newTemplate();
        label.insert("name", "AR example");
        label.insert("lines", QVariantList{QVariantMap{{"code", "AR.level"}, {"points", 10}, {"prefix", "AR "}}});
        QVERIFY(backend.saveTemplate(branchId, label));
        QCOMPARE(backend.resolve(label, item).first().toMap().value("text").toString(), QString("AR 4.2"));
        label.insert("lines", QVariantList{QVariantMap{{"code", "AR.level"}, {"points", 10},
                                                        {"prefix", " AR"}, {"suffix", true}}});
        QCOMPARE(backend.resolve(label, item).first().toMap().value("text").toString(), QString("4.2 AR"));
        label.insert("lines", QVariantList{
            QVariantMap{{"code", "AJ"}, {"trimMode", "beforeFirst"}, {"trimDelimiter", " "}, {"prefix", "A: "}},
            QVariantMap{{"code", "AJ"}, {"trimMode", "afterLast"}, {"trimDelimiter", " "}, {"uppercase", true}},
            QVariantMap{{"code", "CS"}, {"trimMode", "lastChars"}, {"trimCount", 3}}});
        const auto trimmed = backend.resolve(label, item);
        QCOMPARE(trimmed[0].toMap().value("text").toString(), QString("A: The"));
        QCOMPARE(trimmed[1].toMap().value("text").toString(), QString("GUIDE"));
        QCOMPARE(trimmed[2].toMap().value("text").toString(), QString("ADA"));
        label.insert("lines", QVariantList{
            QVariantMap{{"code", "AJ"}, {"trimMode", "beforeNth"}, {"trimDelimiter", " "}, {"trimOccurrence", 2}},
            QVariantMap{{"code", "AJ"}, {"trimMode", "afterNth"}, {"trimDelimiter", " "}, {"trimOccurrence", 2}},
            QVariantMap{{"code", "AJ"}, {"trimMode", "afterNth"}, {"trimDelimiter", " "}, {"trimOccurrence", 4}}});
        const auto byOccurrence = backend.resolve(label, item);
        QCOMPARE(byOccurrence[0].toMap().value("text").toString(), QString("The kitchen"));
        QCOMPARE(byOccurrence[1].toMap().value("text").toString(), QString("guide"));
        QCOMPARE(byOccurrence[2].toMap().value("text").toString(), QString("The kitchen guide"));

        backend.lookup("unknown");
        respond("GET /api/v1/items?external_id=unknown", "Bearer mock-token", "[]", "application/json");
        QTRY_VERIFY(!backend.busy());
        QVERIFY(backend.item().isEmpty());
        Backend denied(path, nullptr, &credentials);
        denied.lookup("001+2");
        respond("POST /api/v1/oauth/token ", "client_secret=demo%26secret",
                "{\"error\":\"Unimplemented grant type\"}", "application/json", "400 Bad Request");
        QTRY_VERIFY(!denied.busy());
        QVERIFY(denied.status().contains("RESTOAuth2ClientCredentials"));
        denied.lookup("001+2");
        respond("POST /api/v1/oauth/token ", "client_secret=demo%26secret",
                "{\"error\":\"private details\"}", "application/json", "403 Forbidden");
        QTRY_VERIFY(!denied.busy());
        QVERIFY(denied.status().contains("HTTP 403"));
        QVERIFY(!denied.status().contains("private details"));

        const auto rule = QVariantMap{{"matchCode", "LOCATION"}, {"matchValue", "STACKS"}};
        QCOMPARE(backend.matchingTemplates({rule}, {{"LOCATION", "stacks"}}).size(), 1);
        QVERIFY(backend.matchingTemplates({rule}, {{"LOCATION", "DISPLAY"}}).isEmpty());
    }

    void sharesBranchesWithoutWorkstationSettings() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        Backend source(dir.filePath("source.json"), nullptr, &credentials);
        QVERIFY(source.saveApiSettings({{"url", "https://127.0.0.1"}, {"clientId", "source-client"}, {"secret", "source-secret"}}));
        QVERIFY(source.savePrintSettings(2, 1.5, {}));
        QVERIFY(source.saveBranch({{"name", "North"}}));
        const auto sourceId = source.branches().first().toMap().value("id").toString();
        auto label = source.newTemplate();
        label.insert("name", "Fiction");
        auto sourceLines = label.value("lines").toList();
        sourceLines.append(QVariantMap{{"code", "YEAR"}, {"points", 8}, {"sameLine", true}});
        label.insert("lines", sourceLines);
        QVERIFY(source.saveTemplate(sourceId, label));
        const auto exportUrl = QUrl::fromLocalFile(dir.filePath("shared.json"));
        QVERIFY(source.saveBranch({{"name", "South"}}));
        const auto omittedId = source.branches().last().toMap().value("id").toString();
        label.insert("name", "South-only template");
        QVERIFY(source.saveTemplate(omittedId, label));
        QVERIFY(!source.exportBranchConfig(exportUrl, {}));
        QVERIFY(!QFile::exists(exportUrl.toLocalFile()));
        QVERIFY(source.exportBranchConfig(exportUrl, {sourceId}));
        QFile file(exportUrl.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto exported = file.readAll();
        file.close();
        QVERIFY(!exported.contains("source-secret"));
        QVERIFY(!exported.contains("source-client"));
        QVERIFY(!exported.contains("127.0.0.1"));
        QVERIFY(!exported.contains("printing"));
        QVERIFY(!exported.contains("South"));

        Backend destination(dir.filePath("destination.json"), nullptr, &credentials);
        QVERIFY(destination.saveBranch({{"name", "NORTH"}}));
        QVERIFY(destination.savePrintSettings(1, 1, {}));
        const auto targetId = destination.branches().first().toMap().value("id").toString();
        auto local = destination.newTemplate();
        local.insert("name", "Fiction");
        QVERIFY(destination.saveTemplate(targetId, local));
        const auto initial = destination.branches();
        const auto localId = initial.first().toMap().value("templates").toList().first().toMap().value("id");
        const auto review = destination.reviewBranchImport(exportUrl).value("rows").toList();
        QCOMPARE(review.size(), 1);
        QVERIFY(review.first().toMap().value("duplicate").toBool());
        QVERIFY(review.first().toMap().value("canOverwrite").toBool());
        QCOMPARE(review.first().toMap().value("defaultAction").toString(), QString("overwrite"));
        QCOMPARE(review.first().toMap().value("comparison").toMap().value("width").toDouble(), 25.4);
        QCOMPARE(review.first().toMap().value("incoming").toMap().value("width").toDouble(), 50.8);
        QCOMPARE(destination.branches(), initial);
        destination.cancelBranchImport();
        QVERIFY(!destination.applyBranchImport({QVariantMap{{"action", "overwrite"}}}));
        QCOMPARE(destination.branches(), initial);

        QVERIFY(!destination.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "skip"}}}));
        QCOMPARE(destination.branches(), initial);

        QVERIFY(!destination.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(!destination.applyBranchImport({QVariantMap{{"action", "rename"}, {"name", "  fiction "}}}));
        QCOMPARE(destination.branches(), initial);
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "rename"}, {"name", "Imported fiction"}}}));
        QCOMPARE(destination.branches().size(), 1);
        const auto templates = destination.branches().first().toMap().value("templates").toList();
        QCOMPARE(templates.size(), 2);
        QCOMPARE(templates.at(0).toMap().value("width").toDouble(), 25.4);
        QCOMPARE(templates.at(1).toMap().value("width").toDouble(), 50.8);
        QCOMPARE(templates.at(1).toMap().value("name").toString(), QString("Imported fiction"));

        QVERIFY(!destination.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "overwrite"}}}));
        const auto updated = destination.branches().first().toMap().value("templates").toList();
        QCOMPARE(updated.size(), 2);
        QCOMPARE(updated.at(0).toMap().value("width").toDouble(), 50.8);
        QCOMPARE(updated.at(0).toMap().value("id"), localId);
        QVERIFY(updated.at(0).toMap().value("lines").toList().at(1).toMap().value("sameLine").toBool());
        QVERIFY(destination.reviewBranchImport(exportUrl).isEmpty());
        QCOMPARE(destination.status(), QString("No changes to import."));
        QCOMPARE(destination.branches().first().toMap().value("templates").toList(), updated);

        Backend empty(dir.filePath("new.json"), nullptr, &credentials);
        const auto newRows = empty.reviewBranchImport(exportUrl).value("rows").toList();
        QCOMPARE(newRows.size(), 1);
        QVERIFY(!newRows.first().toMap().value("duplicate").toBool());
        QCOMPARE(newRows.first().toMap().value("defaultAction").toString(), QString("import"));
        QVERIFY(empty.applyBranchImport({QVariantMap{{"action", "skip"}}}));
        QVERIFY(empty.branches().isEmpty());
        QVERIFY(!empty.reviewBranchImport(exportUrl).isEmpty());
        QVERIFY(empty.applyBranchImport({QVariantMap{{"action", "import"}}}));
        QCOMPARE(empty.branches().size(), 1);
        QVERIFY(destination.sipSettings().isEmpty());
        QCOMPARE(destination.printSettings().value("widthInches").toDouble(), 1.0);
        const auto invalid = dir.filePath("invalid.json");
        QVERIFY(write(invalid, "{\"format\":\"chiroprinter-branches\",\"version\":1,\"branches\":[{\"name\":\"Invalid\"}]}"));
        const auto before = destination.branches();
        QVERIFY(destination.reviewBranchImport(QUrl::fromLocalFile(invalid)).isEmpty());
        QCOMPARE(destination.branches(), before);
    }

    void matchesMultipleRulesAndSharesMode() {
        QTemporaryDir dir;
        Backend source(dir.filePath("source.json"));
        QVERIFY(source.saveBranch({{"name", "MAIN"}}));
        const auto branchId = source.branches().first().toMap().value("id").toString();
        auto label = source.newTemplate();
        label.insert("name", "Multiple rules");
        label.insert("matchRules", QVariantList{QVariantMap{{"code", "LOCATION"}, {"value", "NB"}},
                                                QVariantMap{{"code", "TYPE"}, {"value", "BOOK"}}});
        QCOMPARE(source.matchingTemplates({label}, {{"LOCATION", "nb"}, {"TYPE", "DVD"}}).size(), 1);
        QCOMPARE(source.matchingTemplates({label}, {{"LOCATION", "FIC"}, {"TYPE", "BOOK"}}).size(), 1);
        QVERIFY(source.matchingTemplates({label}, {{"LOCATION", "FIC"}, {"TYPE", "DVD"}}).isEmpty());
        label.insert("matchMode", "and");
        QVERIFY(source.matchingTemplates({label}, {{"LOCATION", "NB"}, {"TYPE", "DVD"}}).isEmpty());
        QCOMPARE(source.matchingTemplates({label}, {{"LOCATION", "nb"}, {"TYPE", "book"}}).size(), 1);
        QVERIFY(source.saveTemplate(branchId, label));

        const auto url = QUrl::fromLocalFile(dir.filePath("export.json"));
        QVERIFY(source.exportBranchConfig(url, {branchId}));
        QFile file(url.toLocalFile());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(file.readAll()).object().value("version").toInt(), 2);
        Backend destination(dir.filePath("destination.json"));
        QVERIFY(!destination.reviewBranchImport(url).isEmpty());
        QVERIFY(destination.applyBranchImport({QVariantMap{{"action", "import"}}}));
        const auto copy = destination.branches().first().toMap().value("templates").toList().first().toMap();
        QCOMPARE(copy.value("matchRules"), label.value("matchRules"));
        QCOMPARE(copy.value("matchMode").toString(), QString("and"));
    }

    void savesDefaultLabelStock() {
        QTemporaryDir dir;
        const auto path = dir.filePath("settings.json");
        Backend backend(path);
        QCOMPARE(backend.newTemplate().value("width").toDouble(), 31.75);
        QCOMPARE(backend.newTemplate().value("height").toDouble(), 25.4);
        QVERIFY(backend.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(!backend.printSettings().value("showWindowsPrintDialog").toBool());
        QVERIFY(!backend.savePrintSettings(0, 1, {}));
        QVERIFY(backend.savePrintSettings(2, 1.5, {}, "mm"));
        Backend reopened(path);
        QCOMPARE(reopened.newTemplate().value("width").toDouble(), 50.8);
        QCOMPARE(reopened.printSettings().value("heightInches").toDouble(), 1.5);
        QCOMPARE(reopened.printSettings().value("unit").toString(), QString("mm"));
        QCOMPARE(reopened.themeId(), QString("dracula"));
        QVERIFY(!reopened.saveTheme("missing"));
        QVERIFY(reopened.saveTheme("solarized-light"));
        Backend themed(path);
        QCOMPARE(themed.themeId(), QString("solarized-light"));
        QCOMPARE(themed.printSettings().value("unit").toString(), QString("mm"));
        QVERIFY(!themed.printSettings().value("showWindowsPrintDialog").toBool());
        QVERIFY(themed.savePrintSettings(2, 1.5, {}, "mm", true, true));
        QVERIFY(themed.savePrintSettings(2, 1.5, {}, "in", false));
        Backend withDialog(path);
        QVERIFY(!withDialog.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(withDialog.printSettings().value("showWindowsPrintDialog").toBool());

        const auto legacyPath = dir.filePath("legacy.json");
        QVERIFY(write(legacyPath, R"({"printing":{"widthInches":1.25,"heightInches":1}})"));
        Backend legacy(legacyPath);
        QVERIFY(legacy.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(!legacy.printSettings().value("showWindowsPrintDialog").toBool());
    }

    void clonesAndFiltersTemplates() {
        QTemporaryDir dir;
        const auto path = dir.filePath("libraries.json");
        MemoryCredentials credentials;
        Backend backend(path, nullptr, &credentials);
        QVERIFY(backend.saveSipSettings({{"host", "127.0.0.1"}, {"port", 6001}, {"institution", "MAIN"},
                                         {"username", "test-user"}, {"password", "test-password"}}));
        QVERIFY(backend.saveBranch({{"name", "Main"}}));
        QVERIFY(backend.saveBranch({{"name", "East"}}));
        const auto first = backend.branches()[0].toMap().value("id").toString();
        const auto second = backend.branches()[1].toMap().value("id").toString();
        auto label = backend.newTemplate();
        label.insert("name", "Adult fiction");
        label.insert("matchCode", "CR");
        label.insert("matchValue", "FIC");
        QVERIFY(backend.saveTemplate(first, label));
        const auto originals = backend.branches()[0].toMap().value("templates").toList();
        QVERIFY(backend.cloneTemplate(second, originals.first().toMap()));
        Backend restored(path);
        const auto copies = restored.branches()[1].toMap().value("templates").toList();
        auto copy = copies.first().toMap();
        QCOMPARE(copy.value("lines"), originals.first().toMap().value("lines"));
        QVERIFY(copy.value("id") != originals.first().toMap().value("id"));
        QCOMPARE(restored.matchingTemplates(copies, {{"CR", "fic"}}).size(), 1);
        QVERIFY(restored.matchingTemplates(copies, {{"CR", "NF"}}).isEmpty());
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("test-password"));
        file.close();
        copy.insert("name", "East fiction");
        QVERIFY(restored.saveTemplate(second, copy));
        QCOMPARE(restored.branches()[0].toMap().value("templates").toList(), originals);
        QVERIFY(restored.removeBranch(first));
        Backend afterDeletion(path);
        QCOMPARE(afterDeletion.branches().size(), 1);
        const auto survivingBranch = afterDeletion.branches().first().toMap();
        QCOMPARE(survivingBranch.value("id").toString(), second);
        QCOMPARE(survivingBranch.value("templates").toList().first().toMap().value("name").toString(),
                 QString("East fiction"));
        QCOMPARE(afterDeletion.sipSettings(), restored.sipSettings());
    }

    void migratesPerLibrarySettings() {
        QTemporaryDir dir;
        const auto path = dir.filePath("libraries.json");
        QVERIFY(write(path, R"([
            {"id":"main","name":"Main","host":"127.0.0.1","port":6001,"institution":"MAIN",
             "username":"test-user","templates":[{"id":"old","name":"Spine"}]},
            {"id":"east","name":"East","host":"127.0.0.2","port":6002,"templates":[]}
        ])"));
        MemoryCredentials credentials;
        Backend backend(path, nullptr, &credentials);
        QCOMPARE(backend.branches().size(), 2);
        QCOMPARE(backend.sipSettings().value("host").toString(), QString("127.0.0.1"));
        QVERIFY(backend.saveBranch({{"id", "east"}, {"name", "East Branch"}}));
        Backend restored(path);
        QCOMPARE(restored.sipSettings().value("port").toInt(), 6001);
        QCOMPARE(restored.branches().last().toMap().value("name").toString(), QString("East Branch"));
        QVERIFY(!restored.branches().last().toMap().contains("host"));
        const auto labels = restored.branches().first().toMap().value("templates").toList();
        QCOMPARE(labels.first().toMap().value("id").toString(), QString("old"));
    }

    void skipsAndSharesTitleWords() {
        QTemporaryDir dir;
        const auto path = dir.filePath("source.json");
        Backend source(path);
        const auto renderWord = [](const Backend &backend, const QString &title) {
            const QVariantMap label{{"lines", QVariantList{QVariantMap{{"code", "TITLE.first"}}}}};
            return backend.resolve(label, {{"AJ", title}}).first().toMap().value("text").toString();
        };
        QCOMPARE(renderWord(source, "“THE, A, An, of Spider-Man”"), QString("Spider-Man"));
        QCOMPARE(renderWord(source, "Of An And"), QString());
        QCOMPARE(renderWord(source, "An—Unexpected Journey"), QString("Unexpected"));
        QCOMPARE(renderWord(source, "It"), QString("It"));
        QVERIFY(source.saveSkippedTitleWords("THE, Adventures\n the"));
        QCOMPARE(source.skippedTitleWords(), (QStringList{"the", "adventures"}));
        QCOMPARE(renderWord(source, "The Adventures of a Cartographer"), QString("of"));
        QCOMPARE(renderWord(source, "A River"), QString("A"));
        Backend reopened(path);
        QCOMPARE(reopened.skippedTitleWords(), source.skippedTitleWords());
        QCOMPARE(renderWord(reopened, "The Adventures of a Cartographer"), QString("of"));
        const QVariantMap rule{{"matchCode", "TITLE.first"}, {"matchValue", "of"}};
        QCOMPARE(reopened.matchingTemplates({rule}, {{"AJ", "The Adventures of a Cartographer"}}).size(), 1);
        QVERIFY(source.saveBranch({{"name", "MAIN"}}));
        const auto branchId = source.branches().first().toMap().value("id").toString();
        const auto url = QUrl::fromLocalFile(dir.filePath("shared.json"));
        QVERIFY(source.exportBranchConfig(url, {branchId}));

        Backend destination(dir.filePath("destination.json"));
        const auto defaults = destination.skippedTitleWords();
        auto review = destination.reviewBranchImport(url);
        QCOMPARE(review.value("skippedTitleWords").toStringList(), source.skippedTitleWords());
        QVERIFY(destination.applyBranchImport({}, false));
        QCOMPARE(destination.branches().size(), 1);
        QCOMPARE(destination.skippedTitleWords(), defaults);

        review = destination.reviewBranchImport(url);
        QVERIFY(review.value("rows").toList().isEmpty());
        QVERIFY(destination.applyBranchImport({}, true));
        QCOMPARE(destination.skippedTitleWords(), source.skippedTitleWords());
        QVERIFY(destination.reviewBranchImport(url).isEmpty());

        const auto legacyPath = dir.filePath("legacy.json");
        QVERIFY(write(legacyPath, R"({"format":"chiroprinter-branches","version":1,"branches":[{"name":"EAST","templates":[]}]})"));
        review = destination.reviewBranchImport(QUrl::fromLocalFile(legacyPath));
        QVERIFY(!review.isEmpty());
        QVERIFY(!review.contains("skippedTitleWords"));
        QVERIFY(destination.applyBranchImport({}, true));
        QCOMPARE(destination.skippedTitleWords(), source.skippedTitleWords());
        QVERIFY(destination.saveSkippedTitleWords(""));
        Backend emptyList(dir.filePath("destination.json"));
        QVERIFY(emptyList.skippedTitleWords().isEmpty());
        QCOMPARE(renderWord(emptyList, "The River"), QString("The"));
    }

#ifdef Q_OS_WIN
    void directWindowsPrintRequiresAvailablePrinter() {
        const QList<QList<QRectF>> pages{{QRectF(4, 4, 5, 2)}};
        const auto result = WindowsPrint::printLabels({}, "Test labels", QSizeF(31.75, 25.4), 0, pages, false);
        QVERIFY(result.status == WindowsPrint::Status::StartError);
    }

    void windowsPrintPlacesMarksAtLabelOffsets() {
        const auto device = CreateCompatibleDC(nullptr);
        QVERIFY(device);
        const auto deleteDevice = qScopeGuard([&] { DeleteDC(device); });
        const auto bitmap = CreateBitmap(128, 128, 1, 1, nullptr);
        QVERIFY(bitmap);
        const auto deleteBitmap = qScopeGuard([&] { DeleteObject(bitmap); });
        const auto previous = SelectObject(device, bitmap);
        QVERIFY(previous);
        const auto deselectBitmap = qScopeGuard([&] { SelectObject(device, previous); });
        QVERIFY(PatBlt(device, 0, 0, 128, 128, WHITENESS));

        const double dotsPerMm = 203.0 / 25.4;
        const double left = 25.4 / 8;
        const double top = 25.4 * 3 / 32;
        const QList<QRectF> marks{{left, top, 5, 2}, {left, top + 5, 5, 2}};
        QVERIFY(WindowsPrint::drawLabelMarks(device, marks, {dotsPerMm, dotsPerMm}, {}));
        const int x = qRound(203.0 / 8);
        const int y = qRound(203.0 * 3 / 32);
        QCOMPARE(GetPixel(device, x - 1, y), RGB(255, 255, 255));
        QCOMPARE(GetPixel(device, x, y - 1), RGB(255, 255, 255));
        QCOMPARE(GetPixel(device, x, y), RGB(0, 0, 0));
        QCOMPARE(GetPixel(device, x - 1, y + 40), RGB(255, 255, 255));
        QCOMPARE(GetPixel(device, x, y + 40), RGB(0, 0, 0));
    }
#endif

    void resolvesAndPrintsReviewedLabel() {
        QTemporaryDir dir;
        MemoryCredentials credentials;
        Backend backend(dir.filePath("libraries.json"), nullptr, &credentials);
        QVERIFY(backend.printSettings().value("usePrinterMargins").toBool());
        QVERIFY(backend.savePrintSettings(1.25, 1, {}, "in", false));
        auto label = backend.newTemplate();
        auto lines = backend.resolve(label, {{"CS", "641.5 ADA"}});
        QCOMPARE(lines.at(0).toMap().value("text").toString(), QString("641.5\nADA"));
        const auto preview = [&](const QVariantMap &stock, const QVariantList &text) {
            return backend.preview(stock, text, false);
        };
        auto shortStock = label;
        shortStock.insert("height", 15.0);
        const auto shortPreview = preview(shortStock, lines);
        QVERIFY(shortPreview.value("fits").toBool());
        const auto previewImage = [](const QVariantMap &result) {
            const auto imageUrl = result.value("image").toString().toLatin1();
            return QImage::fromData(QByteArray::fromBase64(imageUrl.mid(imageUrl.indexOf(',') + 1)));
        };
        const auto image = previewImage(shortPreview);
        QVERIFY(!image.isNull());
        const auto inkOrigin = [](const QImage &picture) {
            QPoint origin(picture.width(), picture.height());
            for (int y = 0; y < picture.height(); ++y) {
                for (int x = 0; x < picture.width(); ++x) {
                    if (qGray(picture.pixel(x, y)) < 128) {
                        origin.setX(qMin(origin.x(), x));
                        origin.setY(qMin(origin.y(), y));
                    }
                }
            }
            return origin;
        };
        const auto appOrigin = inkOrigin(image);
        const auto driverImage = previewImage(backend.preview(shortStock, lines, false, true));
        QCOMPARE(driverImage.size(), image.size());
        const auto driverOrigin = inkOrigin(driverImage);
        const int sideInset = qCeil(image.width() * (25.4 / 8) / label.value("width").toDouble());
        const int topInset = qCeil(image.height() * (25.4 / 16) / shortStock.value("height").toDouble());
        QVERIFY(appOrigin.x() < image.width() && appOrigin.y() < image.height());
        int feedOffset = 0;
        int leftOffset = 0;
#ifdef Q_OS_WIN
        feedOffset = qRound(12 * 25.4 * 3 / 32);
        leftOffset = qRound(12 * 25.4 / 8);
        QVERIFY(driverOrigin.y() >= feedOffset);
        QVERIFY(driverOrigin.x() >= leftOffset);
#endif
        QCOMPARE(appOrigin - driverOrigin, QPoint(qMax(sideInset, leftOffset) - leftOffset, topInset));

        auto wrapped = lines.at(0).toMap();
        wrapped.insert("text", "WWWWWW WWWWWW");
        auto explicitBreak = wrapped;
        explicitBreak.insert("text", "WWWWWW\nWWWWWW");
        const auto wrappedPreview = preview(label, {wrapped});
        QVERIFY(wrappedPreview.value("fits").toBool());
        QCOMPARE(wrappedPreview.value("image"), preview(label, {explicitBreak}).value("image"));
        auto compact = lines.at(0).toMap();
        const QString fiveLines = "A\ny\nÁ\nA\ny";
        compact.insert("text", fiveLines);
        QImage referenceSize(381, 400, QImage::Format_RGB32);
        QPainter reference(&referenceSize);
        QFont font(compact.value("font").toString());
        font.setPixelSize(qRound(compact.value("points").toDouble() * 25.4 / 72 * 12));
        reference.setFont(font);
        const int previousHeight = reference.boundingRect(QRect(39, 0, 303, 400),
            Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, fiveLines).height();
        reference.end();
        auto tightStock = label;
        tightStock.insert("height", (previousHeight + topInset + feedOffset - 1) / 12.0);
        QVERIFY(preview(tightStock, {compact}).value("fits").toBool());
        auto first = compact;
        first.insert("text", "A");
        auto second = first;
        second.insert("sameLine", true);
        auto joined = first;
        joined.insert("text", "A A");
        QCOMPARE(preview(label, {first, second}).value("image"), preview(label, {joined}).value("image"));
        QVERIFY(preview(label, {first, first}).value("image") != preview(label, {joined}).value("image"));

        auto splitFirst = first;
        splitFirst.insert("text", "A\nA");
        joined.insert("text", "A\nA A");
        QCOMPARE(preview(label, {splitFirst, second}).value("image"), preview(label, {joined}).value("image"));
        auto missing = first;
        missing.insert("text", "");
        QCOMPARE(preview(label, {first, missing, second}).value("image"), preview(label, {first, first}).value("image"));

        second.insert("points", 14);
        second.insert("bold", true);
        const auto mixed = previewImage(backend.preview(label, {first, second}, true));
        const auto inkBounds = [&](const QColor &color) {
            QRect bounds;
            for (int y = 0; y < mixed.height(); ++y) {
                for (int x = 0; x < mixed.width(); ++x) {
                    if (mixed.pixelColor(x, y) == color)
                        bounds |= QRect(x, y, 1, 1);
                }
            }
            return bounds;
        };
        const auto leftInk = inkBounds(QColor("#8be9fd"));
        const auto rightInk = inkBounds(QColor("#ff79c6"));
        QVERIFY(!leftInk.isEmpty() && !rightInk.isEmpty());
        QVERIFY(leftInk.right() < rightInk.left());
        QVERIFY(leftInk.top() <= rightInk.bottom() && rightInk.top() <= leftInk.bottom());
        QVERIFY(leftInk.height() < rightInk.height());

        auto moved = first;
        moved.insert("colorIndex", 1);
        const auto plain = preview(label, {first});
        for (const auto &entry : backend.themes()) {
            const auto theme = entry.toMap();
            QVERIFY(backend.saveTheme(theme.value("id").toString()));
            const auto themed = previewImage(backend.preview(label, {moved}, true));
            QCOMPARE(themed.pixelColor(0, 0), QColor(theme.value("background").toString()));
            const QColor ink(theme.value("fields").toStringList().at(1));
            bool found = false;
            for (int y = 0; y < themed.height() && !found; ++y)
                for (int x = 0; x < themed.width() && !found; ++x)
                    found = themed.pixelColor(x, y) == ink;
            QVERIFY(found);
            QCOMPARE(preview(label, {moved}), plain);
        }
        QVERIFY(backend.saveTheme("dracula"));

        auto longWord = first;
        const auto monospace = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        longWord.insert("font", monospace.family());
        longWord.insert("text", "AAAAAAA");
        font.setFamily(monospace.family());
        const auto letterWidth = QFontMetricsF(font, &referenceSize).horizontalAdvance('A');
        auto narrowStock = label;
        narrowStock.insert("width", (qCeil(letterWidth * 4.2) + sideInset + qMax(sideInset, leftOffset)) / 12.0);
        const auto hyphenated = preview(narrowStock, {longWord});
        QVERIFY(hyphenated.value("fits").toBool());
        auto explicitHyphen = longWord;
        explicitHyphen.insert("text", QStringLiteral("AAA\u00adAAAA"));
        QCOMPARE(hyphenated.value("image"), preview(narrowStock, {explicitHyphen}).value("image"));
        explicitHyphen.insert("text", "AAA\nAAAA");
        QVERIFY(hyphenated.value("image") != preview(narrowStock, {explicitHyphen}).value("image"));

        auto overflow = lines.at(0).toMap();
        overflow.insert("text", QString(100, 'W'));
        QVERIFY(!preview(label, {overflow}).value("fits").toBool());
#ifdef Q_OS_LINUX
        auto pdfPath = dir.filePath("label.pdf");
        QPageSize simulatedStock;
        QMarginsF simulatedMargins(0, 1, 0, 1);
        QTimer finishDialog;
        connect(&finishDialog, &QTimer::timeout, this, [&] {
            for (auto *widget : QApplication::topLevelWidgets()) {
                if (auto *dialog = qobject_cast<QPrintDialog *>(widget); dialog && dialog->isVisible()) {
                    dialog->printer()->setOutputFormat(QPrinter::PdfFormat);
                    dialog->printer()->setOutputFileName(pdfPath);
                    if (simulatedStock.isValid())
                        dialog->printer()->setPageSize(simulatedStock);
                    dialog->printer()->setPageMargins(simulatedMargins, QPageLayout::Millimeter);
                    finishDialog.stop();
                    dialog->QDialog::done(QDialog::Accepted);
                    return;
                }
            }
        });
        finishDialog.start(25);
        const QVariantMap job = {{"label", label}, {"lines", lines}};
        QVERIFY2(backend.printBatch({job, job}), qPrintable(backend.status()));
        QFile pdf(pdfPath);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const auto data = pdf.readAll();
        QVERIFY(data.startsWith("%PDF-"));
        QVERIFY(data.contains("/Count 2"));
        QVERIFY(!data.contains("/Subtype /Image"));
        const QRegularExpression pageSize(R"(/MediaBox\s*\[\s*0\s+0\s+([\d.]+)\s+([\d.]+)\s*\])");
        const auto mediaBox = pageSize.match(QString::fromLatin1(data));
        QVERIFY(mediaBox.hasMatch());
        QVERIFY(qAbs(mediaBox.captured(1).toDouble() - 90.0) < 1);
        QVERIFY(qAbs(mediaBox.captured(2).toDouble() - 72.0) < 1);

        simulatedStock = QPageSize(QSizeF(18, 19), QPageSize::Millimeter, "Small label", QPageSize::ExactMatch);
        simulatedMargins = QMarginsF(4, 4, 3, 1);
        auto wideLine = lines.first().toMap();
        wideLine.insert("text", "WWWWWW");
        const QVariantList wideLines{wideLine};
        QVERIFY(preview(label, wideLines).value("fits").toBool());
        const QVariantMap wideJob{{"label", label}, {"lines", wideLines}};
        for (const bool printerMargins : {false, true}) {
            QVERIFY(backend.savePrintSettings(1.25, 1, {}, "in", printerMargins));
            pdfPath = dir.filePath(printerMargins ? "driver-margins.pdf" : "app-margins.pdf");
            finishDialog.start(25);
            QVERIFY2(backend.printBatch({job, wideJob}), qPrintable(backend.status()));
            QFile smallPdf(pdfPath);
            QVERIFY(smallPdf.open(QIODevice::ReadOnly));
            QVERIFY(smallPdf.readAll().contains("/Count 2"));
        }
#endif
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
#ifndef Q_OS_LINUX
        QSKIP("Hyprland socket integration requires Linux.");
#endif
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
#ifndef Q_OS_LINUX
        QSKIP("Hyprland socket integration requires Linux.");
#endif
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        MemoryCredentials credentials;
        Backend backend(dir.filePath("libraries.json"), nullptr, &credentials);
        QTcpServer releaseServer;
        QVERIFY(releaseServer.listen(QHostAddress::LocalHost));
        ReleaseUpdates updates(QUrl(QString("http://127.0.0.1:%1/repos/Ampleforth/Chiroprinter/releases/latest")
                                       .arg(releaseServer.serverPort())));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("updates", &updates);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto press = [&](const QString &name) {
            QQuickItem *button = nullptr;
            QTRY_VERIFY((button = item(window->contentItem(), name)) && button->isVisible());
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              button->mapToScene(button->boundingRect().center()).toPoint());
        };
        auto *autoQuery = item(window->contentItem(), "autoQuery");
        auto *submitBatch = item(window->contentItem(), "submitBatch");
        auto *reviewAutoBatch = item(window->contentItem(), "reviewAutoBatch");
        QVERIFY(autoQuery && submitBatch && reviewAutoBatch);
        QVERIFY(autoQuery->property("checked").toBool());
        QVERIFY(!submitBatch->isVisible());
        QVERIFY(reviewAutoBatch->isVisible());
        const auto rightEdge = [](const QQuickItem *control) {
            return qRound(control->mapToScene(QPointF(control->width(), 0)).x());
        };
        const int reviewRight = rightEdge(reviewAutoBatch);
        press("autoQuery");
        QTRY_VERIFY(!autoQuery->property("checked").toBool());
        QVERIFY(submitBatch->isVisible());
        QVERIFY(!reviewAutoBatch->isVisible());
        QTRY_COMPARE(rightEdge(submitBatch), reviewRight);

        auto *barcode = item(window->contentItem(), "barcode");
        QVERIFY(barcode);
        QTRY_VERIFY(barcode->hasActiveFocus());
        for (const auto key : {Qt::Key_0, Qt::Key_0, Qt::Key_0, Qt::Key_1, Qt::Key_2, Qt::Key_3})
            QTest::keyClick(window, key);
        QCOMPARE(barcode->property("text").toString(), QString("000123"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(window->property("queued").value<QJSValue>().toVariant().toList().size(), 1);
        QCOMPARE(barcode->property("text").toString(), QString());
        QCOMPARE(window->color(), QColor("#282a36"));
        auto *branchSelect = item(window->contentItem(), "branchSelect");
        QVERIFY(branchSelect && !branchSelect->isVisible());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        // A popup may animate out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY(window->setProperty("mode", 2));
        auto *templateInstructions = item(window->contentItem(), "templateInstructions");
        QVERIFY(templateInstructions && templateInstructions->isVisible());
        QVERIFY(backend.saveBranch({{"name", "MAIN"}}));
        QVERIFY(window->setProperty("branchId", backend.branches().first().toMap().value("id")));
        QVERIFY(templateInstructions->isVisible());
        QVERIFY(branchSelect->isVisible());
        press("openHelp");
        QTRY_VERIFY(help->property("opened").toBool());
        QCOMPARE(help->property("title").toString(), QString("Chiroprinter Help"));
        const auto *guide = item(window->contentItem(), "helpScroll");
        QVERIFY(guide);
        QVERIFY(guide->property("contentHeight").toDouble() > guide->height());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        press("openSettings");
        auto *settings = window->findChild<QObject *>("settingsEditor");
        QVERIFY(settings);
        QTRY_VERIFY(settings->property("opened").toBool());
        auto *settingsTabs = item(window->contentItem(), "settingsTabs");
        QVERIFY(settingsTabs);
        QCOMPARE(settingsTabs->property("count").toInt(), 6);
        const auto originalSize = window->size();
        window->resize(window->minimumSize());
        QVERIFY(settingsTabs->setProperty("currentIndex", 3));
        QTRY_VERIFY(settings->property("height").toReal() <= window->height());
        for (const auto &theme : backend.themes()) {
            const auto *tile = item(window->contentItem(), "theme-" + theme.toMap()["id"].toString());
            QVERIFY(tile && tile->isVisible());
            QCOMPARE(tile->property("text").toString(), theme.toMap()["name"].toString());
        }
        press("theme-rosewater");
        QTRY_COMPARE(window->color(), QColor("#fff5f5"));
        window->resize(originalSize);
        press("theme-catppuccin-latte");
        QTRY_COMPARE(window->color(), QColor("#eff1f5"));
        QCOMPARE(backend.themeId(), QString("catppuccin-latte"));
        QVERIFY(item(window->contentItem(), "theme-catppuccin-latte")->property("selected").toBool());
        press("theme-dracula");
        QTRY_COMPARE(window->color(), QColor("#282a36"));
        QVERIFY(settingsTabs->setProperty("currentIndex", 4));
        const auto *wordsInput = item(window->contentItem(), "skippedTitleWordsInput");
        QVERIFY(wordsInput && wordsInput->isVisible());
        QVERIFY(wordsInput->property("text").toString().split('\n').contains("the"));
        QVERIFY(settingsTabs->setProperty("currentIndex", 5));
        auto *licenseText = item(window->contentItem(), "gplLicenseText");
        QVERIFY(licenseText);
        QVERIFY(licenseText->property("text").toString().contains("Preamble"));
        const auto *licenseHeading = item(window->contentItem(), "gplLicenseHeading");
        QVERIFY(licenseHeading);
        QCOMPARE(licenseHeading->property("text").toString(), QString("GNU GENERAL PUBLIC LICENSE"));
        QCOMPARE(licenseHeading->property("horizontalAlignment").toInt(), int(Qt::AlignHCenter));
        const auto *aboutLogo = item(window->contentItem(), "aboutLogo");
        const auto *aboutName = item(window->contentItem(), "aboutAppName");
        const auto *aboutVersion = item(window->contentItem(), "aboutVersion");
        const auto *licenseScroll = item(window->contentItem(), "gplLicenseScroll");
        const auto *moreInfo = item(window->contentItem(), "aboutMoreInfo");
        QVERIFY(aboutLogo && aboutName && aboutVersion && licenseScroll && moreInfo);
        const auto sceneTop = [](const QQuickItem *entry) { return entry->mapToScene(QPointF{}).y(); };
        QTRY_VERIFY(aboutLogo->x() + aboutLogo->width() <= aboutName->x());
        QTRY_VERIFY(sceneTop(aboutVersion) >= sceneTop(aboutLogo) + aboutLogo->height());
        QCOMPARE(aboutVersion->property("text").toString(), QString("Version %1").arg(updates.version()));
        QTRY_VERIFY(aboutVersion->y() < licenseHeading->y());
        QTRY_VERIFY(licenseHeading->y() < licenseScroll->y());
        QTRY_VERIFY(moreInfo->y() >= licenseScroll->y() + licenseScroll->height());
        QVERIFY(settingsTabs->setProperty("currentIndex", 2));
        press("chooseExportBranches");
        auto *picker = window->findChild<QObject *>("exportBranchPicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(picker->property("selected").value<QJSValue>().toVariant().toList().size(), 1);
        press("clearExportBranches");
        QTRY_VERIFY(picker->property("selected").value<QJSValue>().toVariant().toList().isEmpty());
        QQuickItem *choice = nullptr;
        QTRY_VERIFY((choice = item(window->contentItem(), "exportBranchCheckbox")) && choice->isVisible()
                    && choice->width() > 0 && choice->height() > 0);
        choice->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_COMPARE(picker->property("selected").value<QJSValue>().toVariant().toList().size(), 1);
        QVERIFY(QMetaObject::invokeMethod(picker, "close"));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(settingsTabs->setProperty("currentIndex", 1));
        auto *units = item(window->contentItem(), "stockUnits");
        auto *width = item(window->contentItem(), "stockWidth");
        auto *height = item(window->contentItem(), "stockHeight");
        auto *printerMargins = item(window->contentItem(), "usePrinterMargins");
        auto *showPrintDialog = item(window->contentItem(), "showWindowsPrintDialog");
        QVERIFY(units && width && height && printerMargins && showPrintDialog);
        QVERIFY(!showPrintDialog->property("checked").toBool());
#ifdef Q_OS_WIN
        press("showWindowsPrintDialog");
        QVERIFY(showPrintDialog->property("checked").toBool());
#else
        QVERIFY(!showPrintDialog->isVisible());
#endif
        QVERIFY(printerMargins->property("checked").toBool());
        press("usePrinterMargins");
        QVERIFY(!printerMargins->property("checked").toBool());
        QCOMPARE(width->property("text").toString(), QString("1.25"));
        QVERIFY(units->setProperty("currentIndex", 1));
        QVERIFY(QMetaObject::invokeMethod(units, "activated", Q_ARG(int, 1)));
        QCOMPARE(width->property("text").toString(), QString("31.75"));
        QCOMPARE(height->property("text").toString(), QString("25.4"));
        auto *savePrintSettings = item(window->contentItem(), "savePrintSettings");
        QVERIFY(savePrintSettings);
        QVERIFY(QMetaObject::invokeMethod(savePrintSettings, "clicked"));
        QTRY_VERIFY(!settings->property("visible").toBool());
        QCOMPARE(backend.printSettings().value("unit").toString(), QString("mm"));
        Backend reopened(dir.filePath("libraries.json"), nullptr, &credentials);
        QVERIFY(!reopened.printSettings().value("usePrinterMargins").toBool());
#ifdef Q_OS_WIN
        QVERIFY(reopened.printSettings().value("showWindowsPrintDialog").toBool());
#endif
        QCOMPARE(backend.newTemplate().value("width").toDouble(), 31.75);


        press("newTemplate");
        auto *editor = window->findChild<QObject *>("templateEditor");
        QVERIFY(editor);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *ruleField = item(window->contentItem(), "matchRuleField");
        auto *manualValue = item(window->contentItem(), "manualMatchRuleValue");
        auto *matchingRulesPanel = item(window->contentItem(), "matchingRulesPanel");
        QVERIFY(ruleField && manualValue && matchingRulesPanel && matchingRulesPanel->isVisible());
        QCOMPARE(ruleField->property("currentValue").toString(), QString());
        QTcpServer ruleServer;
        QVERIFY(ruleServer.listen(QHostAddress::LocalHost));
        QVERIFY(backend.saveApiSettings({{"url", QString("http://127.0.0.1:%1").arg(ruleServer.serverPort())},
                                         {"clientId", "test"}, {"secret", "test"}}));
        QVERIFY(ruleField->setProperty("currentIndex", 2));
        QVERIFY(QMetaObject::invokeMethod(ruleField, "activated", Q_ARG(int, 2)));
        QTRY_VERIFY(manualValue->isEnabled());
        QCOMPARE(ruleField->property("currentValue").toString(), QString("LOCATION"));
        manualValue->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_F);
        QTest::keyClick(window, Qt::Key_I);
        QTest::keyClick(window, Qt::Key_C);
        QCOMPARE(editor->property("labelDraft").value<QJSValue>().toVariant().toMap().value("matchValue").toString(), QString("fic"));
        const QVariant secondCode = QString("LOCATION"), secondValue = QString("NB");
        QVERIFY(QMetaObject::invokeMethod(editor, "addRule", Q_ARG(QVariant, secondCode), Q_ARG(QVariant, secondValue)));
        auto *modeChoice = item(window->contentItem(), "matchRuleMode");
        QVERIFY(modeChoice);
        QCOMPARE(modeChoice->property("currentValue").toString(), QString("or"));
        QVERIFY(modeChoice->width() >= modeChoice->implicitWidth());
        QVERIFY(modeChoice->setProperty("currentIndex", 1));
        QVERIFY(QMetaObject::invokeMethod(modeChoice, "activated", Q_ARG(int, 1)));
        const auto draft = editor->property("labelDraft").value<QJSValue>().toVariant().toMap();
        QCOMPARE(draft.value("matchMode").toString(), QString("and"));
        QCOMPARE(draft.value("matchRules").toList().size(), 2);
        QVERIFY(!ruleServer.hasPendingConnections());
        QVERIFY(QMetaObject::invokeMethod(editor, "close"));
        QTRY_VERIFY(!editor->property("visible").toBool());
        press("newTemplate");
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *name = item(window->contentItem(), "templateName");
        QVERIFY(name);
        QVERIFY(name->setProperty("text", "Test spine label"));
        auto *firstLineOption = item(window->contentItem(), "templateSameLine0");
        QVERIFY(firstLineOption && !firstLineOption->isVisible());
        press("addLine");
        auto *fixedText = item(window->contentItem(), "fixedText");
        QTRY_VERIFY((fixedText = item(window->contentItem(), "fixedText")));
        fixedText->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_F);
        QTest::keyClick(window, Qt::Key_I);
        QTest::keyClick(window, Qt::Key_C);
        press("templateSameLine1");
        press("saveTemplate");
        const auto saved = backend.branches().first().toMap().value("templates").toList();
        QCOMPARE(saved.size(), 1);
        const auto lines = saved.first().toMap().value("lines").toList();
        QCOMPARE(lines.size(), 2);
        QCOMPARE(lines.at(1).toMap().value("value").toString(), QString("fic"));
        QVERIFY(lines.at(1).toMap().value("sameLine").toBool());

        QTRY_VERIFY(!editor->property("visible").toBool());
        QVERIFY(templateInstructions->isVisible());
        press("editTemplateIcon");
        QTRY_VERIFY(editor->property("opened").toBool());
        QCOMPARE(item(window->contentItem(), "templateName")->property("text").toString(), QString("Test spine label"));
        auto *sameLine = item(window->contentItem(), "templateSameLine1");
        QVERIFY(sameLine && sameLine->property("checked").toBool());
        press("moveLineUp1");
        const auto reordered = editor->property("labelDraft").value<QJSValue>().toVariant().toMap()["lines"].toList();
        QCOMPARE(reordered.first().toMap()["value"].toString(), QString("fic"));
        QCOMPARE(reordered.first().toMap()["colorIndex"].toInt(), 1);
        QCOMPARE(reordered.last().toMap()["colorIndex"].toInt(), 0);
        QVERIFY(QMetaObject::invokeMethod(editor, "close"));
        QTRY_VERIFY(!editor->property("visible").toBool());

        auto importedLabel = saved.first().toMap();
        importedLabel.insert("lines", QVariantList{QVariantMap{{"code", "CS"}, {"points", 10}}});
        QVERIFY(QMetaObject::invokeMethod(editor, "edit", Q_ARG(QVariant, QVariant(importedLabel))));
        QQuickItem *importedLine = nullptr;
        QTRY_VERIFY((importedLine = item(window->contentItem(), "templateBuilderLine")) && importedLine->isVisible());
        QCOMPARE(importedLine->property("code").toString(), QString("CS"));
        QVERIFY(QMetaObject::invokeMethod(editor, "close"));
        QTRY_VERIFY(!editor->property("visible").toBool());

        for (const auto &action : {qMakePair("cloneTemplateIcon", "cloneTemplateDialog"),
                                   qMakePair("deleteTemplateIcon", "deleteTemplateDialog")}) {
            press(QString::fromLatin1(action.first));
            auto *dialog = window->findChild<QObject *>(QString::fromLatin1(action.second));
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("opened").toBool());
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!dialog->property("visible").toBool());
        }
        QCOMPARE(backend.branches().first().toMap().value("templates").toList(), saved);
        auto incoming = saved.first().toMap();
        incoming.insert("width", 38.1);
        auto newImport = backend.newTemplate();
        newImport.insert("name", "New import template");
        const QVariantMap incomingBranch{{"name", "MAIN"}, {"templates", QVariantList{saved.first(), incoming, newImport}}};
        const auto importPath = dir.filePath("incoming.json");
        QVERIFY(write(importPath, QJsonDocument::fromVariant(QVariantMap{{"format", "chiroprinter-branches"},
            {"version", 1}, {"branches", QVariantList{incomingBranch}},
            {"skippedTitleWords", QStringList{"adventures"}}}).toJson()));
        const auto localTitleWords = backend.skippedTitleWords();
        auto *review = window->findChild<QObject *>("importReview");
        QVERIFY(review);
        const QVariant url = QUrl::fromLocalFile(importPath);
        QVERIFY(QMetaObject::invokeMethod(review, "review", Q_ARG(QVariant, url)));
        QTRY_VERIFY(review->property("opened").toBool());
        const auto *importWords = item(window->contentItem(), "importSkippedTitleWords");
        QVERIFY(importWords && importWords->isVisible());
        QVERIFY(!importWords->property("checked").toBool());
        auto *importList = item(window->contentItem(), "templateImportList");
        QVERIFY(importList);
        QCOMPARE(importList->property("count").toInt(), 2);
        auto *existingPreview = item(window->contentItem(), "existingImportPreview");
        auto *incomingPreview = item(window->contentItem(), "incomingImportPreview");
        QVERIFY(existingPreview && existingPreview->isVisible());
        QVERIFY(incomingPreview && incomingPreview->isVisible());
        auto *oldImage = item(existingPreview, "labelPreviewImage");
        auto *newImage = item(incomingPreview, "labelPreviewImage");
        QVERIFY(oldImage && newImage);
        QTRY_VERIFY(oldImage->property("source").toUrl().scheme() == "data");
        QTRY_VERIFY(newImage->property("source").toUrl().scheme() == "data");
        QVERIFY(oldImage->property("source") != newImage->property("source"));
        const QQuickItem *action = nullptr;
        QTRY_VERIFY((action = item(window->contentItem(), "importTemplateAction")) && action->isVisible());
        QCOMPARE(action->property("currentValue").toString(), QString("overwrite"));
        QCOMPARE(backend.branches().first().toMap().value("templates").toList(), saved);
        press("applyTemplateImport");
        QTRY_VERIFY(!review->property("visible").toBool());
        QCOMPARE(backend.skippedTitleWords(), localTitleWords);
        const auto applied = backend.branches().first().toMap().value("templates").toList();
        QCOMPARE(applied.size(), 2);
        QCOMPARE(applied.first().toMap().value("width").toDouble(), 38.1);
        QCOMPARE(applied.first().toMap().value("id"), saved.first().toMap().value("id"));
        QCOMPARE(applied.last().toMap().value("name").toString(), QString("New import template"));
        const auto mainId = window->property("branchId").toString();
        QVERIFY(backend.removeTemplate(mainId, applied.last().toMap().value("id").toString()));
        QVERIFY(backend.saveTemplate(mainId, saved.first().toMap()));
        QCOMPARE(backend.branches().first().toMap().value("templates").toList(), saved);
        auto *templateSearch = item(window->contentItem(), "templateSearch");
        auto *templateGrid = item(window->contentItem(), "templateGrid");
        QVERIFY(templateSearch && templateGrid && templateSearch->isVisible());
        QCOMPARE(templateSearch->parentItem(), branchSelect->parentItem());
        QVERIFY(qAbs(templateSearch->x() + templateSearch->width() - templateSearch->parentItem()->width()) <= 1);
        QVERIFY(qAbs(templateSearch->y() + templateSearch->height() / 2
                     - branchSelect->y() - branchSelect->height() / 2) <= 1);
        QVERIFY(templateSearch->setProperty("text", "unknown template"));
        QTRY_COMPARE(templateGrid->property("count").toInt(), 0);
        QVERIFY(templateSearch->setProperty("text", "  SPINE  "));
        QTRY_COMPARE(templateGrid->property("count").toInt(), 1);
        QVERIFY(templateSearch->setProperty("text", QString()));
        auto *templatePreviewPane = item(window->contentItem(), "templatePreviewPane");
        QVERIFY(templatePreviewPane && templatePreviewPane->isVisible());
        const auto *legend = item(templatePreviewPane, "templatePreviewLegend");
        QVERIFY(legend);
        QTRY_COMPARE(legend->property("count").toInt(), 2);
        const auto *samplePreview = item(templatePreviewPane, "labelPreviewImage");
        QVERIFY(samplePreview);
        QTRY_VERIFY(samplePreview->property("source").toUrl().scheme() == "data");
        const auto originalPreview = samplePreview->property("source");
        auto alternatePreview = backend.newTemplate();
        alternatePreview.insert("name", "Alternate preview");
        alternatePreview.insert("matchRules", QVariantList{QVariantMap{{"code", "TYPE"}, {"value", "BOOK"}}});
        QVERIFY(backend.saveTemplate(mainId, alternatePreview));
        QTRY_COMPARE(templateGrid->property("count").toInt(), 2);
        const auto alternateId = backend.branches().first().toMap().value("templates").toList().last().toMap().value("id").toString();
        QQuickItem *firstRow = nullptr;
        QVERIFY(QMetaObject::invokeMethod(templateGrid, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, firstRow), Q_ARG(int, 0)));
        QVERIFY(firstRow);
        const auto *alternateName = item(firstRow, "templateNameCell");
        QVERIFY(alternateName);
        QCOMPARE(alternateName->property("text").toString(), QString("Alternate preview"));
        const auto *alternateRule = item(firstRow, "templateRuleCell");
        QVERIFY(alternateRule);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          alternateRule->mapToScene(alternateRule->boundingRect().center()).toPoint());
        QTRY_COMPARE(templateGrid->property("previewTemplateId").toString(), alternateId);
        QTRY_COMPARE(legend->property("count").toInt(), 1);
        QTRY_VERIFY(samplePreview->property("source") != originalPreview);
        QQuickItem *secondRow = nullptr;
        QVERIFY(QMetaObject::invokeMethod(templateGrid, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, secondRow), Q_ARG(int, 1)));
        QVERIFY(secondRow);
        const auto *originalName = item(secondRow, "templateNameCell");
        QVERIFY(originalName);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          originalName->mapToScene(originalName->boundingRect().center()).toPoint());
        QTRY_COMPARE(templateGrid->property("previewTemplateId").toString(), saved.first().toMap().value("id").toString());
        QTRY_COMPARE(legend->property("count").toInt(), 2);
        QTRY_COMPARE(samplePreview->property("source"), originalPreview);
        QVERIFY(backend.removeTemplate(mainId, alternateId));
        auto *ruleCell = item(window->contentItem(), "templateRuleCell");
        QVERIFY(ruleCell);
        QCOMPARE(ruleCell->property("text").toString(), QString("Available for all items"));
        const auto originalLabel = saved.first().toMap();
        auto labelWithRules = originalLabel;
        labelWithRules.insert("matchMode", "and");
        labelWithRules.insert("matchRules", QVariantList{
            QVariantMap{{"code", "LOCATION"}, {"value", "NB"}},
            QVariantMap{{"code", "TYPE"}, {"value", "BOOK"}},
            QVariantMap{{"code", "CR"}, {"value", "<FIC&>"}}});
        QVERIFY(backend.saveTemplate(window->property("branchId").toString(), labelWithRules));
        QTRY_VERIFY((ruleCell = item(window->contentItem(), "templateRuleCell")));
        const auto ruleWidth = templateGrid->property("ruleWidth").toDouble() - 24;
        QTRY_VERIFY(qAbs(ruleCell->width() - ruleWidth) <= 1);
        QTRY_VERIFY(ruleCell->property("lineCount").toInt() >= 3);
        const auto operatorColor = [&] { return window->property("ruleOperatorColor").value<QColor>().name(); };
        const QString darkAccent = operatorColor();
        const auto styledRule = [&](const QString &op) {
            const auto separator = QString(" <font color=\"%1\"><b>%2</b></font><br>").arg(operatorColor(), op);
            return QStringList{"Shelving location matches NB", "Item type matches BOOK", "Collection (CR) matches &lt;FIC&amp;&gt;"}.join(separator);
        };
        QCOMPARE(ruleCell->property("text").toString(),
                 styledRule("AND"));
        QTRY_VERIFY(ruleCell->parentItem()->height() > 54);
        labelWithRules.insert("matchMode", "or");
        QVERIFY(backend.saveTemplate(window->property("branchId").toString(), labelWithRules));
        QVERIFY(backend.saveTheme("catppuccin-latte"));
        QTRY_VERIFY(operatorColor() != darkAccent);
        QTRY_VERIFY((ruleCell = item(window->contentItem(), "templateRuleCell"))
                    && ruleCell->property("text").toString() == styledRule("OR"));
        QVERIFY(backend.saveTheme("dracula"));
        auto reviewLabel = originalLabel;
        auto reviewFields = reviewLabel.value("lines").toList();
        reviewFields.append(QVariantMap{{"code", "SERIES"}, {"points", 8}});
        reviewLabel.insert("lines", reviewFields);
        QVERIFY(backend.saveTemplate(window->property("branchId").toString(), reviewLabel));
        const auto mainTemplate = saved.first().toMap().value("id");
        QVERIFY(backend.saveBranch({{"name", "EAST"}}));
        const auto eastBranch = backend.branches().last().toMap().value("id").toString();
        QTRY_COMPARE(branchSelect->property("currentIndex").toInt(), 1);
        QCOMPARE(branchSelect->property("currentValue").toString(), mainId);
        auto eastLabel = backend.newTemplate();
        eastLabel.insert("name", "East spine label");
        QVERIFY(backend.saveTemplate(eastBranch, eastLabel));
        const auto eastTemplate = backend.branches().last().toMap().value("templates").toList().first().toMap().value("id");
        eastLabel.insert("name", "alpha spine label");
        QVERIFY(backend.saveTemplate(eastBranch, eastLabel));
        QTcpServer koha;
        QVERIFY(koha.listen(QHostAddress::LocalHost));
        QVERIFY(backend.saveSipSettings({{"host", "127.0.0.1"}, {"port", koha.serverPort()},
                                         {"institution", "MAIN"}, {"username", "test-user"}, {"password", "test-password"}}));
        QVERIFY(QMetaObject::invokeMethod(window, "resetBatch"));
        for (int i = 0; i < 10; ++i) {
            QVERIFY(barcode->setProperty("text", QString::number(1000 + i)));
            QTest::keyClick(window, Qt::Key_Return);
        }
        QCOMPARE(window->property("queued").value<QJSValue>().toVariant().toList().size(), 10);
        press("submitBatch");
        QTRY_VERIFY(window->property("batchBusy").toBool());
        auto respondToLookup = [&](int barcodeNumber, const QByteArray &home) {
            QTRY_VERIFY_WITH_TIMEOUT(koha.hasPendingConnections(), 3000);
            auto *socket = koha.nextPendingConnection();
            QTRY_VERIFY(socket->bytesAvailable() >= 33);
            socket->readAll();
            socket->write("941\r");
            QTRY_VERIFY(socket->bytesAvailable() >= 32);
            const auto id = QByteArray::number(barcodeNumber);
            QVERIFY(socket->readAll().contains("|AB" + id + "|"));
            socket->write("1803010120261210    120000AB" + id + "|AJBook " + id + "|AQ" + home + "|APOTHER|CS641.5 ADA|\r");
        };
        for (int i = 0; i < 10; ++i)
            respondToLookup(1000 + i, i % 2 == 0 ? "MAIN" : "east");
        QTRY_VERIFY(!window->property("batchBusy").toBool());
        const auto results = window->property("results").value<QJSValue>().toVariant().toList();
        QCOMPARE(results.size(), 10);
        QCOMPARE(results.last().toMap().value("record").toMap().value("AJ").toString(), QString("Book 1009"));
        QVariant eastOptions;
        const auto eastRecord = results.at(1).toMap().value("record");
        QVERIFY(QMetaObject::invokeMethod(window, "optionsFor", Q_RETURN_ARG(QVariant, eastOptions), Q_ARG(QVariant, eastRecord)));
        const auto sortedOptions = eastOptions.value<QJSValue>().toVariant().toList();
        QCOMPARE(sortedOptions.size(), 2);
        QCOMPARE(sortedOptions.first().toMap().value("name").toString(), QString("alpha spine label"));

        QCOMPARE(window->property("stage").toInt(), 1);
        QVERIFY(!window->property("canReview").toBool());
        const auto choose = [&](int barcodeNumber, const QVariant &label) {
            const QVariant barcodeValue = QString::number(barcodeNumber);
            return QMetaObject::invokeMethod(window, "selectTemplate", Q_ARG(QVariant, barcodeValue), Q_ARG(QVariant, label));
        };
        // Choosing the current administrator branch's template for an East item cannot unblock review.
        for (int i = 0; i < 10; ++i)
            QVERIFY(choose(1000 + i, i % 2 == 0 ? mainTemplate : eastTemplate));
        QVERIFY(choose(1001, mainTemplate));
        QVERIFY(!window->property("canReview").toBool());
        QVERIFY(choose(1001, eastTemplate));
        QTRY_VERIFY(window->property("canReview").toBool());
        press("reviewBatch");
        QTRY_COMPARE(window->property("mode").toInt(), 1);
        QQuickItem *preview = nullptr;
        QTRY_VERIFY((preview = item(window->contentItem(), "labelPreviewImage")) && preview->isVisible() && preview->height() > 0);
        QVERIFY(qAbs(preview->width() / preview->height() - 1.25) < 0.001);
        const auto reviewedImage = preview->property("source");
        auto *reviewText = item(window->contentItem(), "reviewText");
        QVERIFY(reviewText);
        QCOMPARE(reviewText->property("text").toString(), QString("641.5\nADA"));
        const auto fitsReviewHeight = [](const QQuickItem *field) {
            const auto top = field->property("topPadding").toDouble();
            const auto bottom = field->property("bottomPadding").toDouble();
            const auto content = field->property("contentHeight").toDouble();
            const auto background = field->property("implicitBackgroundHeight").toDouble();
            return top == bottom && top <= 4 && qAbs(field->height() - qMax(background, content + top + bottom)) <= 1;
        };
        QTRY_VERIFY(fitsReviewHeight(reviewText));
        const auto twoLineHeight = reviewText->height();
        reviewText->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_X);
        const auto jobs = window->property("reviewJobs").value<QJSValue>().toVariant().toList();
        QCOMPARE(jobs.first().toMap().value("lines").toList().first().toMap().value("text").toString(), QString("x"));
        QCOMPARE(jobs.last().toMap().value("lines").toList().first().toMap().value("text").toString(), QString("641.5\nADA"));
        QTRY_VERIFY(preview->property("source") != reviewedImage);
        QTRY_VERIFY(fitsReviewHeight(reviewText) && reviewText->height() < twoLineHeight);
        const auto previewWithoutSeries = preview->property("source");
        auto *missingSeries = item(window->contentItem(), "reviewMissingText");
        QVERIFY(missingSeries && missingSeries->isVisible());
        QTRY_VERIFY(fitsReviewHeight(missingSeries) && missingSeries->height() < twoLineHeight);
        QVERIFY(missingSeries->property("text").toString().isEmpty());
        QCOMPARE(missingSeries->property("placeholderText").toString(), QString("Text to print"));
        press("reviewMissingText");
        QTRY_VERIFY(missingSeries->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_B);
        const auto updatedJobs = window->property("reviewJobs").value<QJSValue>().toVariant().toList();
        const auto series = updatedJobs.first().toMap().value("lines").toList().last().toMap();
        QCOMPARE(series.value("code").toString(), QString("SERIES"));
        QCOMPARE(series.value("text").toString(), QString("b"));
        QTRY_VERIFY(preview->property("source") != previewWithoutSeries);

        QVERIFY(QMetaObject::invokeMethod(window, "resetBatch"));
        press("autoQuery");
        QTRY_VERIFY(window->property("autoQuery").toBool());
        QVERIFY(!submitBatch->isVisible());
        QVERIFY(reviewAutoBatch->isVisible());
        for (int i = 0; i < 2; ++i) {
            QVERIFY(barcode->setProperty("text", QString::number(2000 + i)));
            QTest::keyClick(window, Qt::Key_Return);
        }
        QVERIFY(window->property("batchBusy").toBool());
        respondToLookup(2000, "MAIN");
        respondToLookup(2001, "EAST");
        QTRY_VERIFY(!window->property("batchBusy").toBool());
        QCOMPARE(window->property("stage").toInt(), 0);
        QVERIFY(choose(2000, mainTemplate));
        QVERIFY(choose(2001, eastTemplate));
        QTRY_VERIFY(window->property("canReview").toBool());
        press("reviewAutoBatch");
        QTRY_COMPARE(window->property("mode").toInt(), 1);


        QVERIFY(window->setProperty("mode", 3));
        auto *branchGrid = item(window->contentItem(), "branchGrid");
        QVERIFY(branchGrid && branchGrid->isVisible());
        QQuickItem *mainRow = nullptr;
        QTRY_VERIFY(QMetaObject::invokeMethod(branchGrid, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, mainRow), Q_ARG(int, 1))
                    && mainRow && mainRow->height() > 0);
        QCOMPARE(mainRow->property("branchName").toString(), QString("MAIN"));
        auto *removeMain = item(mainRow, "removeBranch");
        QVERIFY(removeMain);
        const auto removeMainPosition = removeMain->mapToScene(removeMain->boundingRect().center()).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, removeMainPosition);
        auto *deleteDialog = window->findChild<QObject *>("deleteBranchDialog");
        QVERIFY(deleteDialog);
        QTRY_VERIFY(deleteDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!deleteDialog->property("visible").toBool());
        QCOMPARE(backend.branches().size(), 2);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, removeMainPosition);
        QTRY_VERIFY(deleteDialog->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(deleteDialog, "accept"));
        QCOMPARE(backend.branches().size(), 1);
        QCOMPARE(window->property("branchId").toString(), eastBranch);
        QCOMPARE(window->property("queued").value<QJSValue>().toVariant().toList().size(), 2);
        QCOMPARE(window->property("results").value<QJSValue>().toVariant().toList().size(), 2);
        QVERIFY(!window->property("canReview").toBool());

        for (int i = 0; i < 24; ++i) {
            QVERIFY(backend.saveBranch({{"name", QString("Branch %1").arg(i)}}));
            auto label = backend.newTemplate();
            label.insert("name", QString("Template %1").arg(i));
            QVERIFY(backend.saveTemplate(eastBranch, label));
        }
        const auto verifyPinnedHeader = [&](QQuickItem *grid) {
            QVERIFY(grid && grid->isVisible());
            auto *header = grid->property("headerItem").value<QQuickItem *>();
            QVERIFY(header && header->isVisible());
            QVERIFY(QMetaObject::invokeMethod(grid, "positionViewAtEnd"));
            QTRY_VERIFY(grid->property("contentY").toDouble() > header->height());
            QTRY_VERIFY(qAbs(header->mapToItem(grid, QPointF()).y()) <= 1);
        };
        verifyPinnedHeader(branchGrid);
        QVERIFY(window->setProperty("mode", 2));
        verifyPinnedHeader(templateGrid);

        press("openSettings");
        QTRY_VERIFY(settings->property("opened").toBool());
        QVERIFY(settingsTabs->setProperty("currentIndex", 5));
        const auto *releaseNotice = item(window->contentItem(), "releaseNotice");
        QVERIFY(releaseNotice && !releaseNotice->isVisible());
        press("checkForUpdates");
        respondToReleaseCheck(releaseServer, "{\"tag_name\":\"v999.10.0\"}");
        QTRY_VERIFY(releaseNotice->isVisible());
        QVERIFY(QMetaObject::invokeMethod(settings, "close"));
        QTRY_VERIFY(!settings->property("visible").toBool());
        press("dismissReleaseNotice");
        QTRY_VERIFY(!releaseNotice->isVisible());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(SpineLabelTests)
#include "chiroprinter_tests.moc"
