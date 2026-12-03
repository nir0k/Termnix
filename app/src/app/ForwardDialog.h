#pragma once

#include "core/Model.h"

#include <QDialog>

class QFormLayout;
class QLabel;
class QLineEdit;
class QSpinBox;
class QWidget;

namespace ui {
class SegmentedControl;
}

namespace app {

/// Adds or changes a port forwarding rule of a host: its type, where it listens and, for local and
/// remote rules, where connections go.
class ForwardDialog : public QDialog
{
    Q_OBJECT

public:
    /// Edits a rule; a rule without a port is a new one.
    ForwardDialog(const core::Forward &forward, QWidget *parent = nullptr);

    /// Returns the rule as the dialog holds it; valid once accepted.
    core::Forward forward() const;

    /// Checks the fields and accepts the dialog.
    void accept() override;

private:
    /// Shows the destination for local and remote rules, and the hint that fits the rule.
    void updateFields();

    QLabel *m_error;
    ui::SegmentedControl *m_type;
    QLineEdit *m_bindAddress;
    QSpinBox *m_bindPort;
    QWidget *m_destRow;
    QLineEdit *m_destHost;
    QSpinBox *m_destPort;
    QLabel *m_hint;
    QFormLayout *m_form = nullptr;
};

} // namespace app
