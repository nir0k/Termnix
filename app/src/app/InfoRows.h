#pragma once

#include "core/HostStatus.h"
#include "ui/Theme.h"

#include <QColor>
#include <QLabel>
#include <QString>

class QVBoxLayout;

// The rows and sections Info & status is made of (InfoPanel).

namespace app {

/// Returns a label of a text role; @p selectable lets its text be selected and copied.
QLabel *textLabel(const QString &text, ui::TextRole role, bool selectable = false);

/// Returns a label of fixed-width, selectable text, as for addresses.
QLabel *codeLabel(const QString &text);

/// Returns a section of the panel: a title over its rows, which the caller adds to the layout
/// returned through @p rows.
QWidget *section(const QString &title, QVBoxLayout **rows);

/// Returns a section that folds: a title with a chevron over its rows, which the caller adds to the
/// layout returned through @p rows. Whether it is open is read from @p open and kept there, since
/// the panel builds its sections anew with every reading; @p open outlives the section.
/// The title's object name is @p name.
QWidget *foldedSection(const QString &title, const QString &name, bool *open, QVBoxLayout **rows);

/// Returns a row of a share in use: a name and the amounts, a hint below them, such as the device
/// of a file system, and a bar. Long names and hints wrap, so that the row fits the panel. The bar
/// of something that runs out (@p space), such as a disk or the memory, turns to the warning colour
/// from 80 % and to the error colour from 90 %.
QWidget *usageRow(const QString &name, const QString &hint, const QString &amounts, double share,
                  bool space = false);

/// Returns the time since boot as text.
QString uptimeText(qint64 seconds);

/// Returns the name of a kind of radio, such as "Bluetooth".
QString radioTypeText(const QString &type);

/// Returns a row with a coloured dot before a name and a hint.
QWidget *dotRow(const QColor &colour, const QString &name, const QString &hint);

/// Adds a network interface to a section: its state and kind, then its addresses.
void addInterface(QVBoxLayout *rows, const core::NetworkInterface &iface);

} // namespace app
