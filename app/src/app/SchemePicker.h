#pragma once

#include "terminal/Schemes.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QWidget>

class QComboBox;
class QGridLayout;
class QLabel;
class QPushButton;

namespace app {

/// A scheme as a card: a small terminal in its colours and its name below.
class SchemeCard : public QAbstractButton
{
    Q_OBJECT

public:
    explicit SchemeCard(terminal::Scheme scheme, QWidget *parent = nullptr);

    /// Shows another scheme.
    void showScheme(const terminal::Scheme &scheme);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    terminal::Scheme m_scheme;
};

/// The terminal colour schemes as cards, with buttons that import schemes, make a new one from the
/// chosen one, and edit or delete one of the person's own.
class SchemePicker : public QWidget
{
    Q_OBJECT

public:
    explicit SchemePicker(QWidget *parent = nullptr);

    /// Marks the chosen scheme.
    void setScheme(const QString &id);
    /// Returns the marked scheme.
    QString schemeId() const { return m_scheme; }

    /// Returns the schemes' ids.
    static QStringList ids();

Q_SIGNALS:
    void schemeChosen(const QString &id);

private:
    /// Makes the cards anew.
    void rebuild();
    /// Shows which buttons apply to the marked scheme.
    void updateButtons();
    /// Marks a scheme and announces it.
    void choose(const QString &id);
    /// Asks for files and imports their schemes.
    void importFiles();
    /// Edits a copy of the marked scheme and adds it.
    void createScheme();
    /// Edits the marked scheme, one of the person's own.
    void editScheme();
    /// Deletes the marked scheme, one of the person's own, after a question.
    void deleteScheme();
    /// Shows why something failed, or hides the line when empty.
    void showError(const QString &text);

    QString m_scheme;
    QButtonGroup m_group;
    QStringList m_ids;
    QGridLayout *m_grid;
    QLabel *m_error;
    QPushButton *m_edit;
    QPushButton *m_delete;
};

/// Fills a list with the terminal colour schemes to choose from.
///
/// @param combo The list; its items are replaced, each holding a scheme's id.
/// @param none The text of the first item, which chooses no scheme.
/// @param current The scheme to select. One this computer does not have is listed as such, so
///                that it is kept.
void fillSchemes(QComboBox *combo, const QString &none, const QString &current);

} // namespace app
