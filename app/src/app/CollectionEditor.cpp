#include "app/CollectionEditor.h"

#include "app/FormParts.h"
#include "app/Pickers.h"
#include "app/ProtectionDialog.h"
#include "app/SchemePicker.h"
#include "core/Library.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

CollectionEditor::CollectionEditor(core::Library *library, Protector *protector,
                                   core::Collection collection, QWidget *parent)
    : QWidget(parent)
    , m_library(library)
    , m_protector(protector)
    , m_collection(std::move(collection))
    , m_error(new QLabel(this))
{
    const EditorFrame frame = editorFrame(
        this, m_collection.id.isEmpty() ? tr("New collection") : tr("Edit collection"), m_error);
    frame.sections->addWidget(buildGeneral());
    frame.sections->addWidget(buildDefaults());
    connect(frame.cancel, &QPushButton::clicked, this, &CollectionEditor::cancelled);
    connect(frame.save, &QPushButton::clicked, this, &CollectionEditor::save);
    load();
    m_loaded = edited(m_collection);
}

QWidget *CollectionEditor::buildGeneral()
{
    auto [section, form] = formSection(tr("General"), this);
    m_name = new QLineEdit(section);
    m_parent = formCombo(section);
    m_parent->addItem(tr("None (top level)"), QString());
    // A collection cannot go into itself or one of its subcollections.
    QStringList excluded{m_collection.id};
    for (qsizetype i = 0; i < excluded.size() && !m_collection.id.isEmpty(); ++i) {
        for (const core::Collection &c : m_library->collections()) {
            if (c.parentId == excluded.at(i)) {
                excluded.append(c.id);
            }
        }
    }
    const std::function<void(const QString &, int)> add = [&](const QString &parentId, int depth) {
        for (const core::Collection &c : m_library->collections()) {
            if (c.parentId == parentId && (m_collection.id.isEmpty() || !excluded.contains(c.id))) {
                m_parent->addItem(itemIcon(c.icon, c.color),
                                  QString(qsizetype{depth} * 3, u' ') + c.name, c.id);
                add(c.id, depth + 1);
            }
        }
    };
    add(QString(), 0);
    m_description = new QPlainTextEdit(section);
    m_description->setMaximumHeight(ui::Theme::current()->px(4.5));
    // Otherwise it claims the free height of a tall window, which goes to the rows below it.
    m_description->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_description->setPlaceholderText(tr("Optional; shown on the collection's page"));
    m_colour = new ColourButton(tr("Default"), section);
    m_icon = new IconButton(section);
    m_scheme = formCombo(section);
    m_scheme->setObjectName(u"scheme"_s);
    m_scheme->setToolTip(tr("The terminals of its hosts take it, unless a host has its own"));
    form->addRow(tr("Name"), m_name);
    form->addRow(tr("Collection"), m_parent);
    form->addRow(tr("Description"), m_description);
    form->addRow(tr("Colour"), leftAligned(m_colour));
    form->addRow(tr("Icon"), leftAligned(m_icon));
    form->addRow(tr("Terminal colours"), m_scheme);
    form->addRow(tr("Protection"), protectionRow(m_protector, m_collection.id, section));
    connect(m_colour, &ColourButton::colourChanged, m_icon, &IconButton::setColour);
    return section;
}

QWidget *CollectionEditor::buildDefaults()
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *section = new QFrame(this);
    section->setProperty("section", true);
    auto *layout = new QVBoxLayout(section);
    const int pad = theme.px(1);
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(theme.px(0.75));
    m_defaultsToggle = new QToolButton(section);
    m_defaultsToggle->setText(tr("Defaults for new hosts"));
    m_defaultsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_defaultsToggle->setCheckable(true);
    m_defaultsToggle->setIcon(ui::icon(u"ChevronRight"_s));
    layout->addWidget(m_defaultsToggle, 0, Qt::AlignLeft);

    auto *body = new QWidget(section);
    auto *form = new QFormLayout(body);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(theme.px(1));
    form->setVerticalSpacing(theme.px(0.6));
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_identity = formCombo(body);
    m_identity->addItem(tr("None"), QString());
    for (const core::Identity &i : m_library->identities()) {
        m_identity->addItem(ui::icon(u"Profile"_s), i.name, i.id);
    }
    m_jumpHost = formCombo(body);
    fillJumpHosts(m_jumpHost, *m_library, QString());
    auto *note = new QLabel(tr("Filled in when a host is created in this collection; the host can "
                               "change them."),
                            body);
    note->setWordWrap(true);
    ui::setTextRole(note, ui::TextRole::Hint);
    form->addRow(tr("Identity"), m_identity);
    form->addRow(tr("Jump host"), m_jumpHost);
    form->addRow(QString(), note);
    body->setVisible(false);
    layout->addWidget(body);
    connect(m_defaultsToggle, &QToolButton::toggled, this, [this, body](bool open) {
        body->setVisible(open);
        m_defaultsToggle->setIcon(ui::icon(open ? u"ChevronDown"_s : u"ChevronRight"_s));
    });
    return section;
}

void CollectionEditor::load()
{
    m_name->setText(m_collection.name);
    m_parent->setCurrentIndex(std::max(0, m_parent->findData(m_collection.parentId)));
    m_description->setPlainText(m_collection.description);
    m_colour->setColour(m_collection.color);
    m_icon->setGlyph(m_collection.icon);
    fillSchemes(m_scheme, tr("From the collection above or the settings"), m_collection.scheme);
    m_icon->setColour(m_collection.color);
    m_identity->setCurrentIndex(std::max(0, m_identity->findData(m_collection.defaultIdentityId)));
    m_jumpHost->setCurrentIndex(std::max(0, m_jumpHost->findData(m_collection.defaultJumpHostId)));
}

core::Collection CollectionEditor::edited(core::Collection base) const
{
    base.parentId = m_parent->currentData().toString();
    base.name = m_name->text().trimmed();
    base.description = m_description->toPlainText().trimmed();
    base.color = m_colour->colour();
    base.icon = m_icon->glyph();
    base.scheme = m_scheme->currentData().toString();
    base.defaultIdentityId = m_identity->currentData().toString();
    base.defaultJumpHostId = m_jumpHost->currentData().toString();
    return base;
}

void CollectionEditor::save()
{
    const core::Collection wanted = edited(m_collection);
    if (wanted.name.isEmpty()) {
        showProblem(m_error, tr("Enter a name."), m_name);
        return;
    }
    // The collection may have been moved in the sidebar while the tab was open: only what was
    // changed here replaces its place.
    const core::Collection current = m_library->collection(m_collection.id).value_or(m_collection);
    const bool moved = !current.id.isEmpty() && wanted.parentId != m_collection.parentId &&
                       wanted.parentId != current.parentId;
    core::Collection c = edited(current);
    if (!c.id.isEmpty()) {
        c.parentId = current.parentId;
    }
    const core::Result<QString> id = m_library->saveCollection(c);
    if (!id) {
        showProblem(m_error, id.error().message.isEmpty() ? tr("The collection cannot be saved.")
                                                          : id.error().message);
        return;
    }
    m_collection.id = *id;
    if (moved) {
        if (auto ok = m_library->moveCollection(*id, wanted.parentId, QString()); !ok) {
            showProblem(m_error, ok.error().message);
            return;
        }
    }
    Q_EMIT saved(*id);
}

} // namespace app
