#pragma once

#include <QString>

class QCheckBox;
class QLabel;
class QWidget;

// The parts the settings' pages are made of.

namespace app {

/// Creates a label in the section title role.
QLabel *sectionTitle(const QString &text);

/// Creates a muted explanation that wraps.
QLabel *hint(const QString &text);

/// Creates a switch: an on/off setting that applies at once, drawn as the design system's switch.
QCheckBox *toggle(const QString &text);

/// Creates a row of a label and a field.
QWidget *labelled(const QString &label, QWidget *field);

} // namespace app
