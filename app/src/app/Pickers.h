#pragma once

#include <QPushButton>
#include <QString>

namespace ui {
class ColorPopup;
}
class QFrame;

namespace app {

/// One of the icons collections and hosts choose from.
struct ItemIcon
{
    /// The glyph's name in the icon manifest.
    const char *glyph;
    /// The label, in English in every language.
    const char *label;
};

/// Returns the label of a stored item icon, or the glyph name for one not in the list.
QString itemIconLabel(const QString &stored);

/// A button that shows a chosen colour and opens the colour grid in a popup.
class ColourButton : public QPushButton
{
    Q_OBJECT

public:
    /// Creates the button; @p defaultLabel names the choice without a colour, such as
    /// "Default" or "From the collection".
    explicit ColourButton(QString defaultLabel, QWidget *parent = nullptr);

    /// Returns the colour key: a tag colour key, `#rrggbb`, or empty for the default.
    QString colour() const { return m_colour; }
    void setColour(const QString &colour);

Q_SIGNALS:
    void colourChanged(const QString &colour);

private:
    /// Shows the colour and its name on the button.
    void refresh();

    QString m_defaultLabel;
    QString m_colour;
    ui::ColorPopup *m_popup;
};

/// A button that shows a chosen item icon and opens the icons, with a search over them, in a popup.
class IconButton : public QPushButton
{
    Q_OBJECT

public:
    explicit IconButton(QWidget *parent = nullptr);

    QString glyph() const { return m_glyph; }
    void setGlyph(const QString &glyph);
    /// Sets the colour the glyph is drawn in, such as the item's colour.
    void setColour(const QString &colour);

Q_SIGNALS:
    void glyphChanged(const QString &glyph);

private:
    /// Shows the glyph and its label on the button.
    void refresh();
    /// Opens the popup of the icons and the search over their names.
    void openPopup();

    QString m_glyph = QStringLiteral("Server");
    QString m_colour;
};

/// Returns the icon of an item drawn in its colour key (or idle when it has none).
///
/// @param stored The icon's name as the item keeps it.
/// @param colour The item's colour key; empty for the idle colour.
/// @param sidebar Whether it is drawn on the sidebar.
QIcon itemIcon(const QString &stored, const QString &colour, bool sidebar = false);

} // namespace app
