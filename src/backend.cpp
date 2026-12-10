#include "backend.h"
#include "siplookup.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImage>
#include <QJsonDocument>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace {
constexpr int pixelsPerMm = 12;

QString id() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

qsizetype findId(const QVariantList &list, const QString &key) {
    for (qsizetype i = 0; i < list.size(); ++i) {
        if (list[i].toMap().value("id").toString() == key)
            return i;
    }
    return -1;
}

bool validField(const QString &field) {
    static const QRegularExpression code("^[A-Z0-9]{2}$");
    return code.match(field).hasMatch();
}

bool safeValue(const QString &value) {
    return value.size() <= 1024 && !value.contains('|') && !value.contains('\r')
           && !value.contains('\n') && !value.contains(QChar::Null);
}

QSizeF dimensions(const QVariantMap &label) {
    const double width = label.value("width").toDouble();
    const double height = label.value("height").toDouble();
    return width >= 8 && width <= 150 && height >= 8 && height <= 150 ? QSizeF(width, height) : QSizeF();
}

struct RenderedLabel {
    QImage image;
    bool fits = false;
};

RenderedLabel render(const QVariantMap &label, const QVariantList &lines) {
    const auto size = dimensions(label);
    if (!size.isValid() || lines.isEmpty())
        return {};
    QImage image(qRound(size.width() * pixelsPerMm), qRound(size.height() * pixelsPerMm), QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setPen(Qt::black);
    const int margin = pixelsPerMm * 2;
    const int width = image.width() - margin * 2;
    int y = margin;
    bool fits = true;
    painter.setClipRect(QRect(margin, margin, width, image.height() - margin * 2));
    for (const auto &entry : lines) {
        const auto line = entry.toMap();
        const auto value = line.value("text").toString();
        if (value.isEmpty())
            continue;
        QFont font(line.value("font").toString());
        font.setPixelSize(qRound(qBound(4., line.value("points").toDouble(), 96.) * 25.4 / 72 * pixelsPerMm));
        font.setBold(line.value("bold").toBool());
        painter.setFont(font);
        const int align = label.value("centered").toBool() ? Qt::AlignHCenter : Qt::AlignLeft;
        const int flags = align | Qt::AlignTop | Qt::TextWrapAnywhere;
        const QRect available(margin, y, width, image.height());
        const QRect bounds = painter.boundingRect(available, flags, value);
        painter.drawText(available, flags, value);
        y += bounds.height();
        fits = fits && bounds.width() <= width && y <= image.height() - margin;
    }
    painter.end();
    return {image, fits};
}
}

Backend::Backend(const QString &storagePath, QObject *parent)
    : QObject(parent), m_storagePath(storagePath.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/libraries.json" : storagePath) {
    QFile file(m_storagePath);
    if (!file.exists())
        return;
    if (file.open(QIODevice::ReadOnly)) {
        const auto config = QJsonDocument::fromJson(file.readAll());
        if (config.isObject()) {
            const auto settings = config.toVariant().toMap();
            m_branches = settings.value("branches").toList();
            m_sipSettings = settings.value("sip").toMap();
            return;
        }
        if (config.isArray()) {
            // Preserve every branch and template from the earlier per-library layout.
            const auto legacy = config.toVariant().toList();
            for (const auto &row : legacy) {
                const auto entry = row.toMap();
                m_branches.append(QVariantMap{{"id", entry.value("id")}, {"name", entry.value("name")},
                                              {"templates", entry.value("templates")}});
                if (m_sipSettings.isEmpty() && !entry.value("host").toString().isEmpty()) {
                    for (const auto *key : {"host", "port", "institution", "username", "tls", "checksum"})
                        m_sipSettings.insert(key, entry.value(key));
                }
            }
            if (!m_sipSettings.isEmpty())
                report(tr("Existing branches were imported. Review the shared connection in SIP settings."));
            return;
        }
    }
    report(tr("The settings file could not be read."));
}

QStringList Backend::fonts() const {
    return QFontDatabase::families();
}

void Backend::report(const QString &message) {
    m_status = message;
    emit statusChanged();
}

bool Backend::commit(const QVariantList &branches, const QVariantMap &sipSettings) {
    QDir dir = QFileInfo(m_storagePath).absoluteDir();
    QSaveFile file(m_storagePath);
    file.setDirectWriteFallback(false);
    const auto data = QJsonDocument::fromVariant(QVariantMap{{"branches", branches}, {"sip", sipSettings}}).toJson();
    if (!dir.mkpath(".") || !file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        report(tr("Could not save settings: %1").arg(file.errorString()));
        return false;
    }
    const bool changedBranches = m_branches != branches;
    const bool changedSip = m_sipSettings != sipSettings;
    m_branches = branches;
    m_sipSettings = sipSettings;
    if (changedBranches)
        emit branchesChanged();
    if (changedSip)
        emit sipSettingsChanged();
    return true;
}

bool Backend::saveSipSettings(const QVariantMap &settings) {
    const auto host = settings.value("host").toString().trimmed();
    const auto institution = settings.value("institution").toString().trimmed();
    const auto username = settings.value("username").toString();
    const auto password = settings.value("password").toString();
    const int port = settings.value("port").toInt();
    if (host.isEmpty() || institution.isEmpty() || username.isEmpty() || port < 1 || port > 65535
        || !safeValue(host) || !safeValue(institution) || !safeValue(username) || !safeValue(password)) {
        report(tr("Enter a server, valid port, institution and username. SIP values cannot contain line breaks or pipes."));
        return false;
    }
    const QVariantMap sip = {{"host", host}, {"port", port}, {"institution", institution}, {"username", username},
                             {"tls", settings.value("tls").toBool()}, {"checksum", settings.value("checksum").toBool()}};
    const bool sameAccount = sip.value("host") == m_sipSettings.value("host")
        && sip.value("port") == m_sipSettings.value("port") && sip.value("username") == m_sipSettings.value("username")
        && sip.value("institution") == m_sipSettings.value("institution");
    if (!commit(m_branches, sip))
        return false;
    if (!password.isEmpty() || !sameAccount || !m_passwordSet)
        m_password = password;
    m_passwordSet = true;
    report(tr("SIP settings saved."));
    return true;
}

bool Backend::saveBranch(const QVariantMap &branch) {
    const auto name = branch.value("name").toString().trimmed();
    if (name.isEmpty()) {
        report(tr("Enter a branch name."));
        return false;
    }
    auto branches = m_branches;
    const auto index = findId(branches, branch.value("id").toString());
    if (index < 0) {
        branches.append(QVariantMap{{"id", id()}, {"name", name}, {"templates", QVariantList{}}});
    } else {
        auto entry = branches[index].toMap();
        entry.insert("name", name);
        branches[index] = entry;
    }
    if (!commit(branches, m_sipSettings))
        return false;
    report(tr("Branch saved."));
    return true;
}

bool Backend::removeBranch(const QString &branchId) {
    auto branches = m_branches;
    const auto index = findId(branches, branchId);
    if (index < 0 || busy())
        return false;
    branches.removeAt(index);
    if (!commit(branches, m_sipSettings))
        return false;
    report(tr("Branch deleted."));
    return true;
}

QVariantMap Backend::newTemplate() const {
    return {{"id", ""}, {"name", ""}, {"width", 25.4}, {"height", 38.1}, {"centered", false},
            {"matchCode", ""}, {"matchValue", ""},
            {"lines", QVariantList{QVariantMap{{"code", "CS"}, {"value", ""}, {"font", QFontDatabase::systemFont(QFontDatabase::GeneralFont).family()},
                                               {"points", 10}, {"bold", false}, {"split", true}}}}};
}

bool Backend::saveTemplate(const QString &branchId, const QVariantMap &label) {
    auto branches = m_branches;
    const auto branchIndex = findId(branches, branchId);
    if (branchIndex < 0)
        return false;
    const auto lines = label.value("lines").toList();
    if (label.value("name").toString().trimmed().isEmpty() || !dimensions(label).isValid() || lines.isEmpty()) {
        report(tr("Enter a template name, dimensions from 8 to 150 mm, and at least one line."));
        return false;
    }
    const QString matchCode = label.value("matchCode").toString();
    if ((!matchCode.isEmpty() && !validField(matchCode))
        || (matchCode.isEmpty() != label.value("matchValue").toString().isEmpty())) {
        report(tr("Enter both the SIP match field and its value, or leave both blank."));
        return false;
    }
    for (const auto &line : lines) {
        const auto code = line.toMap().value("code").toString();
        const auto size = line.toMap().value("points").toDouble();
        if ((!code.isEmpty() && !validField(code)) || size < 4 || size > 96) {
            report(tr("Each line needs a size from 4 to 96 points. SIP field codes use two letters or digits."));
            return false;
        }
    }
    auto branch = branches[branchIndex].toMap();
    auto templates = branch.value("templates").toList();
    auto entry = label;
    const auto index = findId(templates, label.value("id").toString());
    if (index < 0) {
        entry.insert("id", id());
        templates.append(entry);
    } else {
        templates[index] = entry;
    }
    branch.insert("templates", templates);
    branches[branchIndex] = branch;
    if (!commit(branches, m_sipSettings))
        return false;
    report(tr("Template saved."));
    return true;
}

bool Backend::cloneTemplate(const QString &branchId, const QVariantMap &label) {
    auto copy = label;
    copy.remove("id");
    copy.insert("name", tr("%1 (copy)").arg(label.value("name").toString()));
    return saveTemplate(branchId, copy);
}

bool Backend::removeTemplate(const QString &branchId, const QString &id) {
    auto branches = m_branches;
    const auto branchIndex = findId(branches, branchId);
    if (branchIndex < 0)
        return false;
    auto branch = branches[branchIndex].toMap();
    auto templates = branch.value("templates").toList();
    const auto index = findId(templates, id);
    if (index < 0)
        return false;
    templates.removeAt(index);
    branch.insert("templates", templates);
    branches[branchIndex] = branch;
    if (!commit(branches, m_sipSettings))
        return false;
    report(tr("Template deleted."));
    return true;
}

void Backend::clearItem() {
    m_item.clear();
    emit lookupChanged();
}

void Backend::lookup(const QString &branchId, const QString &input) {
    if (busy())
        return;
    clearItem();
    const auto index = findId(m_branches, branchId);
    if (index < 0) {
        report(tr("Choose a branch before scanning."));
        emit lookupFinished({}, m_status);
        return;
    }
    const auto barcode = input.trimmed();
    if (barcode.isEmpty() || !safeValue(barcode)) {
        report(tr("Enter a valid item barcode."));
        emit lookupFinished({}, m_status);
        return;
    }
    if (m_sipSettings.value("host").toString().isEmpty()) {
        report(tr("Configure the shared connection in SIP settings."));
        emit lookupFinished({}, m_status);
        return;
    }
    if (!m_passwordSet) {
        report(tr("Open SIP settings and enter the password for this session."));
        emit lookupFinished({}, m_status);
        return;
    }
    auto settings = m_sipSettings;
    settings.insert("password", m_password);
    report(tr("Looking up %1…").arg(barcode));
    m_lookup = new SipLookup(settings, barcode, this);
    connect(m_lookup, &SipLookup::finished, this, [this](const QVariantMap &item, const QString &error) {
        m_lookup = nullptr;
        m_item = item;
        report(error);
        emit lookupChanged();
        emit lookupFinished(item, error);
    });
    emit lookupChanged();
    m_lookup->start();
}

void Backend::demo() {
    if (busy())
        return;
    m_item = {{"AB", "100012345"}, {"AJ", "The Library Book"}, {"AQ", "MAIN"}, {"AP", "MAIN"},
              {"CR", "NONFICTION"}, {"CS", "027.4794 ORL 2018"}, {"ZL", "STACKS"}};
    report(tr("Sample item loaded."));
    emit lookupChanged();
}

QVariantList Backend::matchingTemplates(const QVariantList &templates, const QVariantMap &item) const {
    QVariantList matches;
    for (const auto &entry : templates) {
        const auto label = entry.toMap();
        const auto code = label.value("matchCode").toString();
        if (code.isEmpty() || item.value(code).toString().compare(label.value("matchValue").toString(), Qt::CaseInsensitive) == 0)
            matches.append(entry);
    }
    return matches;
}

QVariantList Backend::resolve(const QVariantMap &label, const QVariantMap &item) const {
    QVariantList lines;
    static const QRegularExpression whitespace("\\s+");
    for (const auto &entry : label.value("lines").toList()) {
        auto line = entry.toMap();
        const auto code = line.value("code").toString();
        const auto source = item.value(code).toString();
        QString value = code.isEmpty() ? line.value("value").toString() : source;
        if (!code.isEmpty() && line.value("split").toBool())
            value = value.trimmed().replace(whitespace, "\n");
        line.insert("text", value);
        line.insert("missing", !code.isEmpty() && source.isEmpty());
        lines.append(line);
    }
    return lines;
}

QVariantMap Backend::preview(const QVariantMap &label, const QVariantList &lines) const {
    const auto drawn = render(label, lines);
    QByteArray png;
    if (!drawn.image.isNull()) {
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        drawn.image.save(&buffer, "PNG");
    }
    return {{"fits", drawn.fits}, {"image", png.isEmpty() ? QString() : "data:image/png;base64," + QString::fromLatin1(png.toBase64())}};
}

bool Backend::printBatch(const QVariantList &jobs) {
    if (jobs.isEmpty())
        return false;
    struct Page {
        QSizeF size;
        QImage image;
    };
    QList<Page> pages;
    QSizeF stock(0, 0);
    for (qsizetype i = 0; i < jobs.size(); ++i) {
        const auto job = jobs.at(i).toMap();
        const auto label = job.value("label").toMap();
        const auto lines = job.value("lines").toList();
        auto drawn = render(label, lines);
        if (!drawn.fits) {
            report(tr("Label %1 does not fit. Check its text and dimensions.").arg(i + 1));
            return false;
        }
        bool containsText = false;
        for (const auto &line : lines)
            containsText = containsText || !line.toMap().value("text").toString().trimmed().isEmpty();
        if (!containsText) {
            report(tr("Enter text for label %1 before printing.").arg(i + 1));
            return false;
        }
        const auto size = dimensions(label);
        stock = stock.expandedTo(size);
        pages.append({size, std::move(drawn.image)});
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(tr("Spine labels"));
    printer.setPageSize(QPageSize(stock, QPageSize::Millimeter, tr("Spine labels"), QPageSize::ExactMatch));
    auto layout = printer.pageLayout();
    layout.setMargins(layout.minimumMargins());
    printer.setPageLayout(layout);
    QPrintDialog dialog(&printer);
    dialog.setOption(QAbstractPrintDialog::PrintPageRange, false);
    dialog.setOption(QAbstractPrintDialog::PrintCurrentPage, false);
    dialog.setOption(QAbstractPrintDialog::PrintSelection, false);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    const auto printable = printer.pageLayout().paintRect(QPageLayout::Millimeter);
    const double left = qMax(0., printable.left() - 2);
    const double top = qMax(0., printable.top() - 2);
    if (printable.right() + 0.15 < left + stock.width() - 2
        || printable.bottom() + 0.15 < top + stock.height() - 2) {
        report(tr("The selected printer's printable area is too small. Check the paper size and margins."));
        return false;
    }
    printer.setFullPage(true);
    QPainter painter;
    if (!painter.begin(&printer)) {
        report(tr("Could not start the print job."));
        return false;
    }
    const double x = printer.logicalDpiX() / 25.4;
    const double y = printer.logicalDpiY() / 25.4;
    for (qsizetype i = 0; i < pages.size(); ++i) {
        if (i > 0 && !printer.newPage()) {
            painter.end();
            report(tr("The print job stopped while preparing label %1. Check the printer queue before retrying.").arg(i + 1));
            return false;
        }
        const auto &page = pages.at(i);
        painter.drawImage(QRectF(left * x, top * y, page.size.width() * x, page.size.height() * y), page.image);
    }
    if (!painter.end() || printer.printerState() == QPrinter::Error) {
        report(tr("The print job failed. Check the printer queue before retrying."));
        return false;
    }
    report(tr("Sent %1 label(s) to the printer.").arg(pages.size()));
    return true;
}
