#include "app/SchemeEditor.h"

#include "app/ColorField.h"
#include "app/FormParts.h"
#include "app/SchemePicker.h"
#include "ui/Theme.h"

#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace app {

SchemeEditor::SchemeEditor(const terminal::Scheme &scheme, const QString &title, QWidget *parent)
    : QDialog(parent)
    , m_scheme(scheme)
    , m_error(new QLabel(this))
    , m_name(new QLineEdit(scheme.name, this))
    , m_sample(new SchemeCard(scheme, this))
{
    setWindowTitle(title);
    m_sample->setEnabled(false);
    auto *form = new QFormLayout;
    form->addRow(tr("Name"), m_name);
    const auto row = [this](std::initializer_list<QWidget *> widgets) {
        auto *wrapper = new QWidget(this);
        auto *layout = new QHBoxLayout(wrapper);
        layout->setContentsMargins(0, 0, 0, 0);
        for (QWidget *w : widgets) {
            layout->addWidget(w);
        }
        layout->addStretch();
        return wrapper;
    };
    form->addRow(tr("Background"), row({field(tr("Background"), &terminal::Scheme::background)}));
    form->addRow(tr("Text"), row({field(tr("Text"), &terminal::Scheme::foreground)}));
    form->addRow(tr("Cursor"), row({field(tr("Cursor"), &terminal::Scheme::cursor)}));
    const std::array<QString, 8> names{tr("Black"), tr("Red"),     tr("Green"), tr("Yellow"),
                                       tr("Blue"),  tr("Magenta"), tr("Cyan"),  tr("White")};
    auto *normal = row({});
    auto *bright = row({});
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto at = static_cast<int>(i);
        qobject_cast<QHBoxLayout *>(normal->layout())->insertWidget(at, ansiField(names[i], i));
        qobject_cast<QHBoxLayout *>(bright->layout())
            ->insertWidget(at, ansiField(tr("Bright %1").arg(names[i].toLower()), i + 8));
    }
    form->addRow(tr("Colours"), normal);
    form->addRow(tr("Bright colours"), bright);
    form->addRow(tr("Sample"), m_sample);
    const QPushButton *save = dialogFrame(this, m_error, form, tr("Save"));
    connect(save, &QPushButton::clicked, this, &SchemeEditor::accept);
    connect(m_name, &QLineEdit::textChanged, this, [this](const QString &name) {
        m_scheme.name = name.trimmed();
        m_sample->showScheme(m_scheme);
    });
}

ColorField *SchemeEditor::field(const QString &name, QColor terminal::Scheme::*color)
{
    auto *button = new ColorField(name, this);
    button->setColor(m_scheme.*color);
    connect(button, &ColorField::colorChosen, this, [this, color](const QColor &chosen) {
        m_scheme.*color = chosen;
        m_sample->showScheme(m_scheme);
    });
    return button;
}

ColorField *SchemeEditor::ansiField(const QString &name, std::size_t index)
{
    auto *button = new ColorField(name, this);
    button->setColor(m_scheme.ansi[index]);
    connect(button, &ColorField::colorChosen, this, [this, index](const QColor &chosen) {
        m_scheme.ansi[index] = chosen;
        m_sample->showScheme(m_scheme);
    });
    return button;
}

void SchemeEditor::accept()
{
    if (m_scheme.name.isEmpty()) {
        showProblem(m_error, tr("Enter a name."), m_name);
        return;
    }
    QDialog::accept();
}

} // namespace app
