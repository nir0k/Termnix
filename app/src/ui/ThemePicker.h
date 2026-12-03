#pragma once

#include "ui/Palette.h"

#include <QButtonGroup>
#include <QWidget>

namespace ui {

/// A theme picker: every palette in each variant it has, light ones first, each drawn in its own
/// colours, so the person chooses by sight. The theme decides whether the interface is light or
/// dark. Choosing applies at once.
class ThemePicker : public QWidget
{
    Q_OBJECT

public:
    explicit ThemePicker(QWidget *parent = nullptr);

    /// Marks the current theme without emitting themeChosen().
    void setTheme(PaletteId palette, bool dark);

Q_SIGNALS:
    /// The person chose a palette in its light or dark variant.
    void themeChosen(ui::PaletteId palette, bool dark);

private:
    QButtonGroup m_group;
};

} // namespace ui
