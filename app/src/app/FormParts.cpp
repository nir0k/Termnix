#include "app/FormParts.h"

#include "app/Pickers.h"
#include "core/KeyFile.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

namespace app {

std::pair<QFrame *, QFormLayout *> formSection(const QString &title, QWidget *parent)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *section = new QFrame(parent);
    section->setProperty("section", true);
    auto *layout = new QVBoxLayout(section);
    const int pad = theme.px(1);
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(theme.px(0.75));
    auto *label = new QLabel(title, section);
    ui::setTextRole(label, ui::TextRole::SectionTitle);
    layout->addWidget(label);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(theme.px(1));
    form->setVerticalSpacing(theme.px(0.6));
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    // In a narrow tab a label goes above its field.
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    layout->addLayout(form);
    return {section, form};
}

EditorFrame editorFrame(QWidget *editor, const QString &title, QLabel *error)
{
    const ui::Theme &theme = *ui::Theme::current();
    editor->setProperty("page", true);
    editor->setAttribute(Qt::WA_StyledBackground);
    auto *outer = new QVBoxLayout(editor);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *scroll = new QScrollArea(editor);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget(scroll);
    content->setProperty("page", true);
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    // The column keeps a readable width at the left of a wide tab.
    auto *row = new QHBoxLayout(content);
    row->setContentsMargins(theme.px(1.5), theme.px(1), theme.px(1.5), theme.px(1.5));
    auto *body = new QWidget(content);
    body->setMaximumWidth(theme.px(52));
    row->addWidget(body, 1);
    row->addStretch();
    auto *column = new QVBoxLayout(body);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(theme.px(1));
    auto *heading = new QLabel(title, body);
    ui::setTextRole(heading, ui::TextRole::PageTitle);
    column->addWidget(heading);
    auto *sections = new QVBoxLayout;
    sections->setSpacing(theme.px(1));
    column->addLayout(sections);
    column->addStretch();

    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(theme.px(1.5), theme.px(0.75), theme.px(1.5), theme.px(0.75));
    buttons->setSpacing(theme.px(0.75));
    auto *cancel =
        new QPushButton(QCoreApplication::translate("app::HostEditor", "Cancel"), editor);
    auto *save = new QPushButton(ui::icon(QStringLiteral("Save"), ui::IconTone::OnPrimary),
                                 QCoreApplication::translate("app::HostEditor", "Save"), editor);
    save->setProperty("role", QStringLiteral("primary"));
    error->setProperty("inlineError", true);
    error->setWordWrap(true);
    error->setVisible(false);
    buttons->addWidget(error, 1);
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(save);
    outer->addLayout(buttons);
    return {.sections = sections, .cancel = cancel, .save = save};
}

void showProblem(QLabel *error, const QString &message, QWidget *field)
{
    error->setText(message);
    error->setVisible(true);
    if (field == nullptr) {
        return;
    }
    ui::setStyleProperty(field, "invalid", true);
    const auto clear = [field, error] {
        if (field->property("invalid").toBool()) {
            ui::setStyleProperty(field, "invalid", false);
            error->setVisible(false);
        }
    };
    // The connection ends with the first change, so showing the problem again starts over.
    if (const auto *line = qobject_cast<QLineEdit *>(field)) {
        QObject::connect(line, &QLineEdit::textChanged, field, clear, Qt::SingleShotConnection);
    } else if (const auto *combo = qobject_cast<QComboBox *>(field)) {
        QObject::connect(combo, &QComboBox::currentTextChanged, field, clear,
                         Qt::SingleShotConnection);
    }
    for (QWidget *w = field->parentWidget(); w != nullptr; w = w->parentWidget()) {
        if (auto *scroll = qobject_cast<QScrollArea *>(w)) {
            scroll->ensureWidgetVisible(field);
            break;
        }
    }
    field->setFocus(Qt::OtherFocusReason);
}

void fillJumpHosts(QComboBox *combo, const core::Library &library, const QString &hostId)
{
    // A host leads to @p hostId when its jump hosts, followed in turn, reach it.
    const auto leadsBack = [&](const core::Host &start) {
        QStringList seen;
        for (QString id = start.jumpHostId; !id.isEmpty() && !seen.contains(id);) {
            if (id == hostId) {
                return true;
            }
            seen.append(id);
            const std::optional<core::Host> next = library.host(id);
            id = next ? next->jumpHostId : QString();
        }
        return false;
    };
    combo->clear();
    combo->addItem(QCoreApplication::translate("app::HostEditor", "None"), QString());
    for (const core::Host &h : library.hosts()) {
        if (h.protocol != core::Protocol::Ssh || h.id == hostId ||
            (!hostId.isEmpty() && leadsBack(h))) {
            continue;
        }
        // A locked protected host shows only its name.
        combo->addItem(itemIcon(h.icon, library.hostColor(h)),
                       h.address.isEmpty() ? h.name : h.name + u" — " + h.address, h.id);
    }
}

QComboBox *formCombo(QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(12);
    return combo;
}

QWidget *leftAligned(QWidget *field)
{
    auto *wrapper = new QWidget(field->parentWidget());
    auto *layout = new QHBoxLayout(wrapper);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(field);
    layout->addStretch();
    return wrapper;
}

QPushButton *dialogFrame(QDialog *dialog, QLabel *error, QFormLayout *form,
                         const QString &acceptText)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(dialog);
    layout->setSpacing(theme.px(0.75));
    auto *title = new QLabel(dialog->windowTitle(), dialog);
    ui::setTextRole(title, ui::TextRole::SectionTitle);
    layout->addWidget(title);
    error->setProperty("inlineError", true);
    error->setWordWrap(true);
    error->setVisible(false);
    layout->addWidget(error);
    form->setHorizontalSpacing(theme.px(1));
    form->setVerticalSpacing(theme.px(0.6));
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, dialog);
    QPushButton *accept = buttons->addButton(acceptText, QDialogButtonBox::AcceptRole);
    accept->setProperty("role", QStringLiteral("primary"));
    accept->setDefault(true);
    // The box has polished its buttons already; the new role needs a fresh polish.
    accept->style()->unpolish(accept);
    accept->style()->polish(accept);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    return accept;
}

QString keyGlyph(const QString &type)
{
    return type.startsWith(u"sk-") ? QStringLiteral("UsbDrive") : QStringLiteral("Key");
}

QString keyTypeText(const QString &type)
{
    if (type == u"ssh-ed25519") {
        return QStringLiteral("ED25519");
    }
    if (type == u"ssh-rsa") {
        return QStringLiteral("RSA");
    }
    if (type == u"ssh-dss") {
        return QStringLiteral("DSA");
    }
    if (type.startsWith(u"ecdsa-sha2-nistp")) {
        return QStringLiteral("ECDSA P-") + type.mid(16);
    }
    if (type.startsWith(u"sk-ssh-ed25519")) {
        return QStringLiteral("ED25519-SK");
    }
    if (type.startsWith(u"sk-ecdsa")) {
        return QStringLiteral("ECDSA-SK");
    }
    return type;
}

QString certificateText(const QString &certificate)
{
    if (certificate.trimmed().isEmpty()) {
        return {};
    }
    const std::optional<core::Certificate> cert = core::readCertificate(certificate);
    if (!cert) {
        return QCoreApplication::translate("app::FormParts", "Not a certificate Termnix can read");
    }
    QStringList parts;
    if (!cert->keyId.isEmpty()) {
        parts.append(cert->keyId);
    }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QLocale locale;
    if (cert->validBefore.isValid() && cert->validBefore < now) {
        parts.append(QCoreApplication::translate("app::FormParts", "expired on %1")
                         .arg(locale.toString(cert->validBefore.toLocalTime().date(),
                                              QLocale::ShortFormat)));
    } else if (cert->validAfter.isValid() && cert->validAfter > now) {
        parts.append(
            QCoreApplication::translate("app::FormParts", "valid from %1")
                .arg(locale.toString(cert->validAfter.toLocalTime().date(), QLocale::ShortFormat)));
    } else if (cert->validBefore.isValid()) {
        parts.append(QCoreApplication::translate("app::FormParts", "valid until %1")
                         .arg(locale.toString(cert->validBefore.toLocalTime().date(),
                                              QLocale::ShortFormat)));
    } else {
        parts.append(QCoreApplication::translate("app::FormParts", "valid forever"));
    }
    parts.append(QCoreApplication::translate("app::FormParts", "signed by %1").arg(cert->signer));
    return parts.join(QStringLiteral(" · "));
}

} // namespace app
