#include "app/Transfers.h"

#include "app/FileList.h"
#include "app/Settings.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace app {

namespace {

/// Returns the last part of a path.
QString lastPart(const QString &path)
{
    QString trimmed = path;
    while (trimmed.size() > 1 && trimmed.endsWith(u'/')) {
        trimmed.chop(1);
    }
    return trimmed.mid(trimmed.lastIndexOf(u'/') + 1);
}

/// Returns a duration in seconds as "5 s", "3 min" or "2 h".
QString durationText(qint64 seconds)
{
    if (seconds < 60) {
        return TransferList::tr("%1 s").arg(seconds);
    }
    if (seconds < 3600) {
        return TransferList::tr("%1 min").arg((seconds + 30) / 60);
    }
    return TransferList::tr("%1 h").arg((seconds + 1800) / 3600);
}

} // namespace

void TransferQueue::setSftp(core::Sftp *sftp)
{
    if (sftp == m_sftp) {
        return;
    }
    for (const QMetaObject::Connection &wire : std::as_const(m_wires)) {
        disconnect(wire);
    }
    m_wires.clear();
    failRunning(tr("The connection closed."));
    m_sftp = sftp;
    if (!sftp) {
        return;
    }
    m_wires.append(connect(sftp, &core::Sftp::progressed, this,
                           [this](quint64 id, qint64 done, qint64 total, const QString &) {
                               for (Transfer &t : m_transfers) {
                                   if (t.id != id || t.state != Transfer::State::Running) {
                                       continue;
                                   }
                                   t.done = done;
                                   t.total = total;
                                   if (t.sample.elapsed() >= 500) {
                                       const double now = static_cast<double>(done - t.sampleDone) *
                                                          1000.0 /
                                                          static_cast<double>(t.sample.elapsed());
                                       t.speed = t.speed > 0 ? (t.speed * 0.6) + (now * 0.4) : now;
                                       t.sampleDone = done;
                                       t.sample.restart();
                                   }
                                   Q_EMIT changed();
                               }
                           }));
    m_wires.append(connect(sftp, &core::Sftp::finished, this,
                           [this](quint64 id, core::Sftp::Outcome outcome, const QString &error) {
                               for (Transfer &t : m_transfers) {
                                   if (t.id != id || t.state != Transfer::State::Running) {
                                       continue;
                                   }
                                   t.state = Transfer::State::Failed;
                                   if (outcome == core::Sftp::Outcome::Done) {
                                       t.state = Transfer::State::Done;
                                   } else if (outcome == core::Sftp::Outcome::Cancelled) {
                                       t.state = Transfer::State::Cancelled;
                                   }
                                   t.error = error;
                                   Q_EMIT changed();
                                   if (outcome == core::Sftp::Outcome::Done) {
                                       Q_EMIT completed(t.upload, t.target);
                                   }
                               }
                           }));
    // A connection that goes takes its transfers with it.
    m_wires.append(connect(sftp, &QObject::destroyed, this,
                           [this] { failRunning(tr("The connection closed.")); }));
}

bool TransferQueue::start(bool upload, const QStringList &sources, const QString &targetDir,
                          const QStringList &existing, QWidget *parent)
{
    if (!m_sftp || sources.isEmpty()) {
        return false;
    }
    QStringList clashes;
    for (const QString &source : sources) {
        if (existing.contains(lastPart(source))) {
            clashes.append(lastPart(source));
        }
    }
    const Conflict conflict = Settings::currentFiles().conflict;
    core::Existing policy =
        conflict == Conflict::Skip ? core::Existing::Skip : core::Existing::Replace;
    if (!clashes.isEmpty() && conflict == Conflict::Ask) {
        QMessageBox box(
            QMessageBox::Question, upload ? tr("Upload") : tr("Download"),
            clashes.size() == 1
                ? tr("“%1” exists already in %2.").arg(clashes.first(), targetDir)
                : tr("%n items exist already in %1.", nullptr, static_cast<int>(clashes.size()))
                      .arg(targetDir),
            QMessageBox::NoButton, parent);
        box.setTextFormat(Qt::PlainText);
        box.setInformativeText(tr("Folders are merged; files that exist in them are replaced or "
                                  "skipped the same way."));
        const QPushButton *replace = box.addButton(
            clashes.size() == 1 ? tr("Replace") : tr("Replace all"), QMessageBox::AcceptRole);
        const QPushButton *skip = box.addButton(clashes.size() == 1 ? tr("Skip") : tr("Skip all"),
                                                QMessageBox::ActionRole);
        box.setDefaultButton(box.addButton(QMessageBox::Cancel));
        box.exec();
        if (box.clickedButton() == skip) {
            policy = core::Existing::Skip;
        } else if (box.clickedButton() != replace) {
            return false;
        }
    }
    Transfer t;
    t.upload = upload;
    t.name = sources.size() == 1 ? lastPart(sources.first())
                                 : tr("%n items", nullptr, static_cast<int>(sources.size()));
    t.target = targetDir;
    t.id = upload ? m_sftp->upload(sources, targetDir, policy)
                  : m_sftp->download(sources, targetDir, policy);
    t.sample.start();
    m_transfers.append(t);
    Q_EMIT changed();
    return true;
}

void TransferQueue::cancel(quint64 id)
{
    if (m_sftp) {
        m_sftp->cancel(id);
    }
}

void TransferQueue::clearFinished()
{
    m_transfers.removeIf([](const Transfer &t) { return t.state != Transfer::State::Running; });
    Q_EMIT changed();
}

int TransferQueue::running() const
{
    return static_cast<int>(
        std::ranges::count(m_transfers, Transfer::State::Running, &Transfer::state));
}

void TransferQueue::failRunning(const QString &error)
{
    bool any = false;
    for (Transfer &t : m_transfers) {
        if (t.state == Transfer::State::Running) {
            t.state = Transfer::State::Failed;
            t.error = error;
            any = true;
        }
    }
    if (any) {
        Q_EMIT changed();
    }
}

TransferList::TransferList(TransferQueue *queue, bool compact, QWidget *parent)
    : QWidget(parent)
    , m_queue(queue)
    , m_compact(compact)
    , m_rows(new QVBoxLayout)
{
    const ui::Theme &theme = *ui::Theme::current();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    if (!compact) {
        auto *header = new QWidget(this);
        auto *head = new QHBoxLayout(header);
        head->setContentsMargins(theme.px(0.75), theme.px(0.2), theme.px(0.5), theme.px(0.2));
        auto *title = new QLabel(tr("Transfers"), header);
        ui::setTextRole(title, ui::TextRole::Label);
        m_count = new QLabel(header);
        ui::setTextRole(m_count, ui::TextRole::Hint);
        m_clear = new QPushButton(tr("Clear finished"), header);
        m_clear->setFlat(true);
        head->addWidget(title);
        head->addWidget(m_count, 1);
        head->addWidget(m_clear);
        layout->addWidget(header);
        connect(m_clear, &QPushButton::clicked, m_queue, &TransferQueue::clearFinished);
    }
    layout->addLayout(m_rows);
    connect(m_queue, &TransferQueue::changed, this, &TransferList::rebuild);
    rebuild();
}

void TransferList::rebuild()
{
    if (m_content) {
        m_content->hide();
        m_content->deleteLater();
    }
    const ui::Theme &theme = *ui::Theme::current();
    m_content = new QWidget(this);
    auto *column = new QVBoxLayout(m_content);
    column->setContentsMargins(theme.px(0.75), theme.px(0.4), theme.px(0.75), theme.px(0.4));
    column->setSpacing(theme.px(0.5));
    const QList<Transfer> &all = m_queue->transfers();
    int done = 0;
    int shown = 0;
    const int glyph = theme.px(0.9);
    for (qsizetype i = all.size() - 1; i >= 0; --i) {
        const Transfer &t = all.at(i);
        const bool running = t.state == Transfer::State::Running;
        done += t.state == Transfer::State::Done ? 1 : 0;
        // Compact, only what runs shows, or the last failure while nothing runs.
        if (m_compact && !running &&
            (t.state != Transfer::State::Failed || shown > 0 || m_queue->running() > 0)) {
            continue;
        }
        ++shown;
        auto *row = new QWidget(m_content);
        row->setObjectName(u"transferRow"_s);
        auto *rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(theme.px(0.25));
        auto *line = new QHBoxLayout;
        auto *icon = new QLabel(row);
        QString glyphName = t.upload ? u"Upload"_s : u"Download"_s;
        if (t.state == Transfer::State::Done) {
            glyphName = u"StatusOk"_s;
        } else if (t.state == Transfer::State::Failed) {
            glyphName = u"StatusError"_s;
        }
        icon->setPixmap(ui::icon(glyphName).pixmap(glyph, glyph));
        auto *name = new QLabel(t.name, row);
        name->setTextFormat(Qt::PlainText);
        QString detail;
        if (running) {
            const int percent =
                t.total > 0 ? static_cast<int>((t.done * 100) / std::max<qint64>(t.total, 1)) : 0;
            detail = m_compact
                         ? tr("%1% · %2/s").arg(percent).arg(sizeText(static_cast<qint64>(t.speed)))
                         : tr("→ %1 · %2 of %3 · %4/s")
                               .arg(t.target, sizeText(t.done), sizeText(t.total),
                                    sizeText(static_cast<qint64>(t.speed)));
            if (!m_compact && t.speed > 1 && t.total > t.done) {
                detail += u" · "_s + tr("%1 left").arg(durationText(static_cast<qint64>(
                                         static_cast<double>(t.total - t.done) / t.speed)));
            }
        } else if (t.state == Transfer::State::Done) {
            detail = tr("→ %1 · %2 · done").arg(t.target, sizeText(t.total));
        } else if (t.state == Transfer::State::Cancelled) {
            detail = tr("cancelled");
        } else {
            detail = t.error;
        }
        auto *hint = new QLabel(detail, row);
        hint->setTextFormat(Qt::PlainText);
        ui::setTextRole(hint, ui::TextRole::Hint);
        line->addWidget(icon);
        line->addWidget(name);
        line->addWidget(hint, 1);
        if (running) {
            auto *cancel = new QToolButton(row);
            cancel->setIcon(ui::icon(u"Close"_s));
            cancel->setToolTip(tr("Cancel"));
            line->addWidget(cancel);
            connect(cancel, &QToolButton::clicked, m_queue,
                    [queue = m_queue, id = t.id] { queue->cancel(id); });
        }
        rowLayout->addLayout(line);
        if (running) {
            auto *bar = new QProgressBar(row);
            bar->setRange(0, 1000);
            bar->setValue(t.total > 0 ? static_cast<int>((t.done * 1000) / t.total) : 0);
            rowLayout->addWidget(bar);
        }
        column->addWidget(row);
    }
    m_rows->addWidget(m_content);
    if (m_count) {
        m_count->setText(tr("%1 active · %2 done").arg(m_queue->running()).arg(done));
        m_clear->setEnabled(m_queue->running() < all.size());
    }
    // Compact and idle, the list takes no room.
    m_content->setVisible(!m_compact || shown > 0);
    setVisible(!m_compact || shown > 0);
}

} // namespace app
