#pragma once

#include <QString>

class QWidget;

namespace app {

/// A yes or no question whose answers name what they do: an accepting button and Cancel. Texts are
/// plain: names that people and servers choose are not read as markup.
struct Question
{
    QString title;
    QString text;
    /// The accepting button's text, such as "Delete".
    QString accept;
    /// A further explanation below the text; empty for none.
    QString detail{};
    /// Whether it warns of a loss: it shows the warning sign, and a stray Enter cancels.
    bool warning = false;
};

/// Asks a question in a dialog and waits for the answer.
///
/// @param parent The window the question belongs to.
/// @param question The question.
/// @return Whether it was accepted.
bool confirm(QWidget *parent, const Question &question);

} // namespace app
