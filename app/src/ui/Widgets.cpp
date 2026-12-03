#include "ui/Widgets.h"

#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <array>

namespace ui {

namespace {

/// Returns the theme of the running application; widgets exist only after it is created.
const Theme &theme()
{
    Q_ASSERT(Theme::current() != nullptr);
    return *Theme::current();
}

/// Renders a glyph to a pixmap of @p size pixels for a label.
QPixmap glyph(const QString &name, IconTone tone, int size, const QWidget *widget)
{
    return icon(name, tone).pixmap(QSize(size, size), widget->devicePixelRatioF());
}

} // namespace

EmptyState::EmptyState(QWidget *parent)
    : QWidget(parent)
    , m_icon(new QLabel(this))
    , m_title(new QLabel(this))
    , m_text(new QLabel(this))
    , m_action(new QPushButton(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->addStretch();
    for (QLabel *label : {m_icon, m_title, m_text}) {
        label->setAlignment(Qt::AlignCenter);
        layout->addWidget(label);
    }
    m_text->setWordWrap(true);
    setTextRole(m_title, TextRole::SectionTitle);
    setTextRole(m_text, TextRole::Muted);
    m_action->setProperty("role", QStringLiteral("primary"));
    layout->addWidget(m_action, 0, Qt::AlignCenter);
    layout->addStretch();
    connect(m_action, &QPushButton::clicked, this, &EmptyState::actionTriggered);
    connect(Theme::current(), &Theme::changed, this, &EmptyState::updateIcon);
}

void EmptyState::setContent(const QString &iconName, const QString &title, const QString &text,
                            const QString &action)
{
    m_iconName = iconName;
    m_title->setText(title);
    m_text->setText(text);
    m_text->setVisible(!text.isEmpty());
    m_action->setText(action);
    m_action->setVisible(!action.isEmpty());
    updateIcon();
}

void EmptyState::updateIcon()
{
    m_icon->setPixmap(glyph(m_iconName, IconTone::Idle, theme().px(2.5), this));
}

Notice::Notice(QWidget *parent)
    : QFrame(parent)
    , m_icon(new QLabel(this))
    , m_text(new QLabel(this))
    , m_action(new QPushButton(this))
    , m_secondaryAction(new QPushButton(this))
{
    auto *layout = new QHBoxLayout(this);
    const int pad = theme().px(0.75);
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->addWidget(m_icon, 0, Qt::AlignTop);
    layout->addWidget(m_text, 1);
    layout->addWidget(m_secondaryAction, 0, Qt::AlignVCenter);
    layout->addWidget(m_action, 0, Qt::AlignVCenter);
    connect(m_secondaryAction, &QPushButton::clicked, this, &Notice::secondaryActionTriggered);
    m_text->setWordWrap(true);
    m_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connect(m_action, &QPushButton::clicked, this, &Notice::actionTriggered);
    connect(Theme::current(), &Theme::changed, this, &Notice::updateIcon);
    hide();
}

void Notice::showNotice(Kind kind, const QString &text, const QString &action,
                        const QString &secondaryAction)
{
    m_kind = kind;
    static constexpr std::array<const char *, 3> Names{"error", "warning", "info"};
    setStyleProperty(this, "notice", QString::fromLatin1(Names.at(static_cast<std::size_t>(kind))));
    m_text->setText(text);
    m_action->setText(action);
    m_action->setVisible(!action.isEmpty());
    m_secondaryAction->setText(secondaryAction);
    m_secondaryAction->setVisible(!secondaryAction.isEmpty());
    updateIcon();
    show();
}

void Notice::updateIcon()
{
    QString name = QStringLiteral("Info");
    if (m_kind == Kind::Error) {
        name = QStringLiteral("Error");
    } else if (m_kind == Kind::Warning) {
        name = QStringLiteral("Warning");
    }
    const IconTone tone = m_kind == Kind::Error ? IconTone::Error : IconTone::Idle;
    m_icon->setPixmap(glyph(name, tone, theme().px(1.25), this));
}

SegmentedControl::SegmentedControl(QWidget *parent)
    : QFrame(parent)
{
    setProperty("segmented", true);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(2);
    m_group.setExclusive(true);
    connect(&m_group, &QButtonGroup::idClicked, this,
            [this](int id) { Q_EMIT changed(m_values.at(id)); });
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
}

void SegmentedControl::addOption(const QString &text, const QVariant &value)
{
    auto *button = new QToolButton(this);
    button->setText(text);
    button->setCheckable(true);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_group.addButton(button, static_cast<int>(m_values.size()));
    m_values.append(value);
    layout()->addWidget(button);
}

void SegmentedControl::setOptionText(const QVariant &value, const QString &text)
{
    if (QAbstractButton *button = m_group.button(static_cast<int>(m_values.indexOf(value)))) {
        button->setText(text);
    }
}

void SegmentedControl::setValue(const QVariant &value)
{
    if (QAbstractButton *button = m_group.button(static_cast<int>(m_values.indexOf(value)))) {
        button->setChecked(true);
    }
}

QVariant SegmentedControl::value() const
{
    const int id = m_group.checkedId();
    return id < 0 ? QVariant() : m_values.at(id);
}

QFrame *settingsSection(QLabel *title, std::initializer_list<QWidget *> rows)
{
    const Theme &theme = *Theme::current();
    auto *section = new QFrame;
    section->setProperty("section", true);
    auto *layout = new QVBoxLayout(section);
    const int pad = theme.px(1.0);
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(theme.px(0.6));
    setTextRole(title, TextRole::SectionTitle);
    layout->addWidget(title);
    for (QWidget *row : rows) {
        layout->addWidget(row);
    }
    return section;
}

QWidget *settingsPage(std::initializer_list<QWidget *> sections)
{
    const Theme &theme = *Theme::current();
    auto *content = new QWidget;
    // The column keeps a readable width at the left of a wide tab.
    auto *row = new QHBoxLayout(content);
    row->setContentsMargins(theme.px(1.0), theme.px(1.0), theme.px(1.0), theme.px(1.0));
    auto *column = new QWidget(content);
    column->setMaximumWidth(theme.px(52));
    row->addWidget(column, 1);
    row->addStretch();
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(theme.px(1.0));
    for (QWidget *section : sections) {
        layout->addWidget(section);
    }
    layout->addStretch();
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);
    return scroll;
}

QWidget *settingsRow(std::initializer_list<QWidget *> widgets)
{
    auto *row = new QWidget;
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    for (QWidget *widget : widgets) {
        layout->addWidget(widget);
    }
    layout->addStretch();
    return row;
}

} // namespace ui
