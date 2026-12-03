#pragma once

#include <QByteArray>
#include <QList>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;

namespace app {

/// The steps of opening something with a security key, on a lock screen or an unlock page: the
/// key is found among those plugged in without a touch, its PIN is asked when it needs one, and
/// a touch reads its secret. The owner checks the secret and calls fail() when it does not open.
class SecurityKeyStep : public QWidget
{
    Q_OBJECT

public:
    /// A registered security key that may open it.
    struct Candidate
    {
        QString id;
        QString name;
        bool pin = true;
        QByteArray credentialId;
        QByteArray hmacSalt;
    };

    /// @param backText The text of the button that leaves the key's steps.
    /// @param parent The parent widget.
    explicit SecurityKeyStep(const QString &backText, QWidget *parent = nullptr);

    /// Looks for one of the keys among those plugged in and goes on from there.
    void start(const QList<Candidate> &candidates);
    /// Shows why the secret did not open it and lets the person try again.
    void fail(const QString &message);
    /// Returns whether a key is being looked for or touched.
    bool isBusy() const { return m_busy; }

Q_SIGNALS:
    /// The key with @p id produced its secret.
    void secretRead(const QString &id, const QByteArray &secret);
    /// The person left the key's steps.
    void back();
    /// An error to show to the person.
    void failed(const QString &message);

private:
    /// Asks the found key for its secret: the PIN first when it needs one, then a touch.
    void touch();
    /// Shows a step: a title, a hint, the PIN field when @p pin, and Try again when @p retry.
    void showStep(const QString &title, const QString &hint, bool pin, bool retry);
    /// Disables the controls while the key is busy.
    void setBusy(bool busy);

    QList<Candidate> m_candidates;
    Candidate m_found;
    QString m_path;
    bool m_busy = false;
    QLabel *m_title;
    QLabel *m_hint;
    QLineEdit *m_pin;
    QPushButton *m_action;
    QPushButton *m_back;
};

} // namespace app
