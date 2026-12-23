// The sidebar of MainWindow in wide and narrow windows (the design system's narrow tiled windows):
// beside the content from NarrowWidth up; below it, hidden at first and shown over the content, and
// below OnePaneWidth over the whole window, so that one area shows at a time. The window itself is
// in MainWindow.cpp.

#include "app/MainWindow.h"
#include "app/Sidebar.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QSplitter>
#include <QToolButton>

namespace app {

namespace {

/// Below this width the sidebar starts hidden and is shown over the content.
constexpr int NarrowWidth = 900;
/// Below this width the sidebar shown over the content takes the whole window.
constexpr int OnePaneWidth = 600;

} // namespace

void MainWindow::setSidebarShown(bool shown)
{
    if (!m_narrow) {
        m_sidebar->setVisible(shown);
        m_wideShown = shown;
        updateSidebarButton();
        return;
    }
    if (shown) {
        layoutOverlay();
        m_sidebar->show();
        m_sidebar->raise();
        m_sidebar->setFocus(Qt::OtherFocusReason);
        qApp->installEventFilter(this);
    } else {
        m_sidebar->hide();
        qApp->removeEventFilter(this);
    }
    updateSidebarButton();
}

void MainWindow::toggleSidebarByButton(bool shown)
{
    const QToolButton *pressed = shown ? m_sidebarButton : m_sidebarHide;
    const bool focused = pressed->hasFocus();
    setSidebarShown(shown);
    if (focused) {
        (shown ? m_sidebarHide : m_sidebarButton)->setFocus(Qt::TabFocusReason);
    }
}

void MainWindow::updateSidebarButton()
{
    // isHidden() also answers before the window itself is on the screen.
    m_sidebarButton->setVisible(m_sidebar->isHidden());
}

void MainWindow::closeOverlay()
{
    if (m_narrow && m_sidebar->isVisible()) {
        setSidebarShown(false);
    }
}

void MainWindow::placeSidebar()
{
    const bool narrow = width() < NarrowWidth;
    if (narrow == m_narrow) {
        return;
    }
    m_narrow = narrow;
    if (narrow) {
        // Taken out of the splitter, it lies on the page over the content, hidden until asked.
        if (m_sidebar->isVisible() && m_sidebar->width() > 0) {
            m_sidebarWidth = m_sidebar->width();
        }
        m_sidebar->hide();
        m_sidebar->setParent(m_main);
        updateSidebarButton();
        return;
    }
    qApp->removeEventFilter(this);
    const int total = m_splitter->width();
    m_splitter->insertWidget(0, m_sidebar);
    if (m_sidebarWidth > 0) {
        m_splitter->setSizes({m_sidebarWidth, std::max(total - m_sidebarWidth, 1)});
    }
    m_sidebar->setVisible(m_wideShown);
    updateSidebarButton();
}

void MainWindow::layoutOverlay()
{
    const ui::Theme &theme = *ui::Theme::current();
    const int gap = theme.px(0.4);
    const QRect area = m_main->rect().adjusted(gap, gap, -gap, -gap);
    const int wanted = m_sidebarWidth > 0 ? m_sidebarWidth : theme.px(18);
    const int sidebarWidth = width() < OnePaneWidth ? area.width() : std::min(wanted, area.width());
    m_sidebar->setGeometry(area.left(), area.top(), sidebarWidth, area.height());
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    placeSidebar();
    if (m_narrow && m_sidebar->isVisible()) {
        layoutOverlay();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    // While the sidebar lies over the content, a click elsewhere in the window or Esc puts it
    // away; menus and dialogs of its own are other windows and keep it.
    if (m_narrow && m_sidebar->isVisible()) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *widget = qobject_cast<QWidget *>(watched);
            if (widget && widget->window() == this && widget != m_sidebar &&
                !m_sidebar->isAncestorOf(widget)) {
                setSidebarShown(false);
            }
        } else if (event->type() == QEvent::KeyPress &&
                   static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            auto *widget = qobject_cast<QWidget *>(watched);
            // A search that has text is cleared first.
            const auto *search = qobject_cast<QLineEdit *>(watched);
            if (widget && (!search || search->text().isEmpty()) &&
                (widget == m_sidebar || m_sidebar->isAncestorOf(widget))) {
                setSidebarShown(false);
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

} // namespace app
