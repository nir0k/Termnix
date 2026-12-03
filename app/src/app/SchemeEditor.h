#pragma once

#include "terminal/Schemes.h"

#include <QDialog>

class QLabel;
class QLineEdit;

namespace app {

class ColorField;
class SchemeCard;

/// The dialog that edits a terminal colour scheme of the person's own: its name and its nineteen
/// colours, with a sample that follows them.
class SchemeEditor : public QDialog
{
    Q_OBJECT

public:
    /// @param scheme The scheme the fields start from.
    /// @param title The window title.
    /// @param parent The parent widget.
    SchemeEditor(const terminal::Scheme &scheme, const QString &title, QWidget *parent = nullptr);

    /// Returns the scheme as the fields have it.
    terminal::Scheme scheme() const { return m_scheme; }

public Q_SLOTS:
    /// Accepts the dialog once the scheme has a name.
    void accept() override;

private:
    /// Creates the button of one of the scheme's colours.
    ColorField *field(const QString &name, QColor terminal::Scheme::*color);
    /// Creates the button of one of the sixteen ANSI colours.
    ColorField *ansiField(const QString &name, std::size_t index);

    terminal::Scheme m_scheme;
    QLabel *m_error;
    QLineEdit *m_name;
    SchemeCard *m_sample;
};

} // namespace app
