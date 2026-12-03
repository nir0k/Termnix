#include "app/Confirm.h"

#include <QAbstractButton>
#include <QMessageBox>

namespace app {

bool confirm(QWidget *parent, const Question &question)
{
    QMessageBox box(question.warning ? QMessageBox::Warning : QMessageBox::Question, question.title,
                    question.text, QMessageBox::Yes | QMessageBox::Cancel, parent);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(question.detail);
    box.button(QMessageBox::Yes)->setText(question.accept);
    box.setDefaultButton(question.warning ? QMessageBox::Cancel : QMessageBox::Yes);
    return box.exec() == QMessageBox::Yes;
}

} // namespace app
