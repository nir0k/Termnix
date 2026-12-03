#include "app/SettingsParts.h"

#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QLabel>

namespace app {

QLabel *sectionTitle(const QString &text)
{
    auto *label = new QLabel(text);
    ui::setTextRole(label, ui::TextRole::SectionTitle);
    return label;
}

QLabel *hint(const QString &text)
{
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    ui::setTextRole(label, ui::TextRole::Hint);
    return label;
}

QCheckBox *toggle(const QString &text)
{
    auto *box = new QCheckBox(text);
    box->setProperty("switch", true);
    return box;
}

QWidget *labelled(const QString &label, QWidget *field)
{
    auto *text = new QLabel(label);
    ui::setTextRole(text, ui::TextRole::Label);
    text->setMinimumWidth(ui::Theme::current()->px(9));
    text->setBuddy(field);
    return ui::settingsRow({text, field});
}

} // namespace app
