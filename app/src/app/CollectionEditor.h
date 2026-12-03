#pragma once

#include "core/Model.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QToolButton;

namespace core {
class Library;
}

namespace app {

class Protector;

class ColourButton;
class IconButton;

/// The collection editor, shown in a tab: name, parent, description, colour and icon in popups, and
/// the folded defaults for new hosts; Cancel/Save.
class CollectionEditor : public QWidget
{
    Q_OBJECT

public:
    /// Edits a collection; one without id is created by Save.
    /// @param library The library.
    /// @param protector Protects the collection, from its Protection row.
    /// @param collection The collection; one without id is a new one.
    /// @param parent The parent widget.
    CollectionEditor(core::Library *library, Protector *protector, core::Collection collection,
                     QWidget *parent = nullptr);

    /// Returns the collection's id; empty for a new one not saved yet.
    QString collectionId() const { return m_collection.id; }
    /// Returns whether the fields were changed since they were filled.
    bool hasUnsavedChanges() const { return edited(m_collection) != m_loaded; }

Q_SIGNALS:
    /// The collection was saved under @p id.
    void saved(const QString &id);
    void cancelled();

private:
    /// Builds the sections.
    QWidget *buildGeneral();
    QWidget *buildDefaults();
    /// Fills the fields from the collection.
    void load();
    /// Returns @p base with the values of the fields, whether or not it can be saved so.
    core::Collection edited(core::Collection base) const;
    /// Validates the fields and saves the collection.
    void save();

    core::Library *m_library;
    Protector *m_protector;
    core::Collection m_collection;
    /// The collection as the fields had it once filled.
    core::Collection m_loaded;
    QLabel *m_error;
    QLineEdit *m_name = nullptr;
    QComboBox *m_parent = nullptr;
    QPlainTextEdit *m_description = nullptr;
    ColourButton *m_colour = nullptr;
    IconButton *m_icon = nullptr;
    QComboBox *m_scheme = nullptr;
    QToolButton *m_defaultsToggle = nullptr;
    QComboBox *m_identity = nullptr;
    QComboBox *m_jumpHost = nullptr;
};

} // namespace app
