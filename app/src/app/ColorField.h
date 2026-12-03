#pragma once

#include <QAbstractButton>
#include <QColor>

namespace app {

/// A button that shows a colour and opens the colour dialog to change it.
class ColorField : public QAbstractButton
{
    Q_OBJECT

public:
    /// @param title The dialog's title, also the button's tooltip and its name for screen readers.
    /// @param parent The parent widget.
    explicit ColorField(const QString &title, QWidget *parent = nullptr);

    QColor color() const { return m_color; }
    /// Shows a colour without emitting colorChosen().
    void setColor(const QColor &color);
    QSize sizeHint() const override;

Q_SIGNALS:
    /// The person chose a colour.
    void colorChosen(const QColor &color);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QColor m_color;
};

} // namespace app
