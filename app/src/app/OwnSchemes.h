#pragma once

#include "core/Error.h"
#include "terminal/Schemes.h"

#include <QObject>
#include <QString>

namespace app {

/// The terminal colour schemes the person imported or made: one file each, in Windows Terminal's
/// format, in `$XDG_CONFIG_HOME/termnix/schemes`. They count like the built-in ones everywhere a
/// scheme is chosen.
///
/// One object is current at a time (current()); it is made by the application, or by a test.
class OwnSchemes : public QObject
{
    Q_OBJECT

public:
    /// Reads the schemes and becomes the current object.
    explicit OwnSchemes(QObject *parent = nullptr);
    ~OwnSchemes() override;

    OwnSchemes(const OwnSchemes &) = delete;
    OwnSchemes &operator=(const OwnSchemes &) = delete;

    /// Returns the current object; null when none was made.
    static OwnSchemes *current();

    /// Stores a scheme: a new one when it has no id, otherwise in place of the one with its id.
    ///
    /// @return The scheme's id, or why it cannot be stored.
    core::Result<QString> save(terminal::Scheme scheme);
    /// Deletes a scheme; what used it takes the default one.
    core::Result<void> remove(const QString &id);

    /// Imports the schemes of a file; a name that is taken gets a number.
    ///
    /// @param path The file.
    /// @return The ids of the imported schemes, or why none was.
    core::Result<QStringList> import(const QString &path);

Q_SIGNALS:
    /// A scheme was added, changed or deleted.
    void changed();

private:
    /// Reads the schemes from their files and makes them known to the terminals.
    void load();

    QString m_folder;
};

} // namespace app
