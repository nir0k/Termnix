#pragma once

#include "ui/Palette.h"

#include <QFont>
#include <QObject>
#include <QTemporaryDir>

#include <memory>
#include <optional>
#include <utility>

class QWidget;

namespace ui {

/// Returns the stable storage key of a theme: the palette's key and its variant, such as
/// `github-light` or `monokai-dark`.
QString themeKey(PaletteId palette, bool dark);

/// Parses a stored theme key.
///
/// @param key The stored key.
/// @return The palette and whether its dark variant is meant; no value for a key Termnix does
///         not know or a light variant the palette does not have.
std::optional<std::pair<PaletteId, bool>> themeFromKey(const QString &key);

/// The text roles. Widgets take their size and colour from a role, never from a
/// size chosen for one screen.
enum class TextRole {
    PageTitle,
    SectionTitle,
    Body,
    BodySmall,
    Muted,
    Hint,
    Label,
    LabelSmall,
    Code,
};

/// The interface theme: the chosen palette in its light or dark variant, resolved to colour roles
/// and applied to the whole application as a QPalette and a style sheet generated from the roles.
///
/// One instance exists while the application runs; icons and custom painting read the current
/// roles from it and repaint on changed().
class Theme : public QObject
{
    Q_OBJECT

public:
    /// Creates the theme and makes it the current one; call apply() once the application exists.
    explicit Theme(QObject *parent = nullptr);
    ~Theme() override;

    Theme(const Theme &) = delete;
    Theme &operator=(const Theme &) = delete;

    /// Returns the theme of the running application, or nullptr before one is created.
    static Theme *current();

    /// Returns the palette in use.
    PaletteId palette() const { return m_palette; }
    /// Returns whether the dark variant is in use.
    bool isDark() const { return m_dark; }

    /// Chooses the theme and re-applies it when it changed.
    ///
    /// @param palette The palette.
    /// @param dark Whether its dark variant is used; a palette without a light variant is always
    ///        dark.
    void setTheme(PaletteId palette, bool dark);

    /// Chooses the accent colour and the contrast, and re-applies the theme when they changed.
    ///
    /// @param accent The interface's own accent colour; invalid for the theme's.
    /// @param highContrast Whether texts, lines and marks stand out more.
    void setAdjustments(const QColor &accent, bool highContrast);

    /// Returns the colour roles of the variant being shown.
    const Roles &roles() const { return m_roles; }

    /// Returns the colour roles of the main window's sidebar: the palette's dark variant in both
    /// modes, so the sidebar stays dark as in Bear, on the variant's card colour, so that it stands
    /// out from the window's background as a panel.
    const Roles &sidebarRoles() const { return m_sidebarRoles; }

    /// Returns the root size unit in device-independent pixels: the pixel size of the
    /// application font, so every size follows the person's font setting.
    int rem() const;

    /// Converts a size in rem to device-independent pixels, rounded.
    int px(double rems) const;

    /// Returns the font of a text role.
    QFont font(TextRole role) const;

    /// Applies the palette and the style sheet to the application and emits changed().
    void apply();

Q_SIGNALS:
    /// Emitted after the theme was applied with different roles or sizes.
    void changed();

private:
    /// Returns roles with the accent colour and the contrast chosen.
    Roles adjusted(Roles roles) const;
    /// Writes the images of the style sheet in the current roles and size: checkbox marks,
    /// switches, the arrows of lists and number fields, and the sidebar's chevrons; returns their
    /// folder.
    QString writeIndicatorImages();

    PaletteId m_palette = PaletteId::GitHub;
    bool m_dark = false;
    QColor m_accent;
    bool m_highContrast = false;
    Roles m_roles;
    Roles m_sidebarRoles;
    bool m_installed = false;
    /// Images for the style sheet, one folder per set of colours and size.
    std::unique_ptr<QTemporaryDir> m_images;
};

/// Assigns a text role to a label or button: the style sheet gives it the role's font and colour.
void setTextRole(QWidget *widget, TextRole role);

/// Sets a property the style sheet selects on, such as the active state of a filter chip, and
/// applies the matching rules at once.
///
/// @param widget The widget.
/// @param name The property's name.
/// @param value Its new value.
void setStyleProperty(QWidget *widget, const char *name, const QVariant &value);

} // namespace ui
