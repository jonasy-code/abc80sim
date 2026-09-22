#include "abc80window.h"
#include "abc80screen.h"

#include <QApplication>
#include <QGuiApplication>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QWindow>

/* Colours of the plastic card */
static const QColor CardFace(0xec, 0xe4, 0xcc);
static const QColor CardEdge(0xc8, 0xbe, 0xa0);
static const QColor CardShadow(0x6a, 0x62, 0x50);
static const QColor CardInk(0x20, 0x1c, 0x18);

static const int TabHeight = 22;
static const int Margin = 10;
static const int AnimationMs = 350;

/* ------------------------------------------------------------------ */

CardTab::CardTab(QWidget *parent) : QWidget(parent), m_open(false) {
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::NoFocus);
  setToolTip(tr("Felkoder: pull out the error code card"));
}

QSize CardTab::sizeHint() const { return QSize(100, TabHeight); }

void CardTab::setOpen(bool open) {
  m_open = open;
  update();
}

void CardTab::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);

  /* Dark strip: the slot under the keyboard */
  p.fillRect(rect(), QColor(0x30, 0x2c, 0x28));

  /* The protruding edge of the card, with a finger notch */
  QRectF card(rect().adjusted(0, 0, 0, 0));
  QLinearGradient grad(card.topLeft(), card.bottomLeft());
  grad.setColorAt(0.0, CardFace.lighter(105));
  grad.setColorAt(1.0, CardEdge);
  p.fillRect(card, grad);
  p.setPen(CardShadow);
  p.drawLine(card.bottomLeft(), card.bottomRight());

  QRectF notch(width() / 2.0 - 30, -8, 60, 16);
  p.setBrush(QColor(0x30, 0x2c, 0x28));
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(notch, 8, 8);

  p.setPen(CardInk);
  QFont f = font();
  f.setPointSizeF(9.5);
  f.setBold(true);
  f.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
  p.setFont(f);
  p.drawText(rect().adjusted(12, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("FELKODER"));
  p.drawText(rect().adjusted(0, 0, -12, 0), Qt::AlignRight | Qt::AlignVCenter,
             m_open ? QStringLiteral("▲") : QStringLiteral("▼"));
}

void CardTab::mousePressEvent(QMouseEvent *event) {
  if (event->button() == Qt::LeftButton)
    emit clicked();
}

/* ------------------------------------------------------------------ */

CardView::CardView(const QImage &card, QWidget *parent)
    : QWidget(parent), m_card(card) {
  setFocusPolicy(Qt::NoFocus);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

/* Card image height, in logical pixels, when drawn to fill the given
   width with a small margin around it. */
int CardView::heightForWidth(int width) const {
  int w = qMax(1, width - 2 * Margin);
  return int(qint64(m_card.height()) * w / m_card.width()) + 2 * Margin;
}

QSize CardView::sizeHint() const {
  int w = 640;
  return QSize(w, heightForWidth(w));
}

void CardView::resizeEvent(QResizeEvent *) {
  setMinimumHeight(heightForWidth(width()));
}

void CardView::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.fillRect(rect(), CardFace);

  int w = qMax(1, width() - 2 * Margin);
  int h = int(qint64(m_card.height()) * w / m_card.width());
  QRect target(Margin, Margin, w, h);

  /* Tint the grayscale scan to the colour of the plastic card */
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.drawImage(target, m_card);
  p.setCompositionMode(QPainter::CompositionMode_Multiply);
  p.fillRect(target, CardFace);
}

/* ------------------------------------------------------------------ */

Abc80Window::Abc80Window(QWidget *parent)
    : QWidget(parent), m_open(false), m_screenHeightWhenClosed(0) {
  setWindowTitle(QStringLiteral("ABC80"));

  m_screen = new Abc80Screen(this);

  m_tab = new CardTab(this);
  connect(m_tab, &CardTab::clicked, this, &Abc80Window::toggleCard);

  QImage card(QStringLiteral(":/card/errlist.png"));
  m_card = new CardView(card, this);

  m_drawer = new QScrollArea(this);
  m_drawer->setWidget(m_card);
  m_drawer->setWidgetResizable(true);
  m_drawer->setFrameShape(QFrame::NoFrame);
  m_drawer->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_drawer->setFocusPolicy(Qt::NoFocus);
  m_drawer->viewport()->setAutoFillBackground(true);
  QPalette pal = m_drawer->viewport()->palette();
  pal.setColor(QPalette::Window, CardFace);
  m_drawer->viewport()->setPalette(pal);
  m_drawer->setFixedHeight(0);

  QVBoxLayout *layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  QMenuBar *menuBar = new QMenuBar(this);
  QMenu *machine = menuBar->addMenu(tr("&Machine"));
  QAction *reset =
      machine->addAction(tr("&Reset"), this, &Abc80Window::resetRequested);
  reset->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
  reset->setStatusTip(tr("Restart the ABC80 (like switching it off and on)"));
  QAction *cardAction = machine->addAction(tr("&Error code card"), this,
                                           &Abc80Window::toggleCard);
  cardAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));
  machine->addSeparator();
  QAction *quit = machine->addAction(tr("&Quit"), qApp, &QApplication::quit);
  quit->setShortcut(QKeySequence::Quit);
  quit->setMenuRole(QAction::QuitRole);
  layout->setMenuBar(menuBar);

  layout->addWidget(m_screen, 1);
  layout->addWidget(m_tab, 0);
  layout->addWidget(m_drawer, 0);

  m_animation = new QPropertyAnimation(this, "drawerHeight", this);
  m_animation->setDuration(AnimationMs);
  m_animation->setEasingCurve(QEasingCurve::OutCubic);

  /* Keyboard input always belongs to the emulated machine */
  setFocusProxy(m_screen);
}

int Abc80Window::drawerHeight() const { return m_drawer->height(); }

void Abc80Window::setDrawerHeight(int height) {
  m_drawer->setFixedHeight(height);
  /* Grow or shrink the window instead of squeezing the screen */
  if (m_screenHeightWhenClosed > 0)
    resize(width(), m_screenHeightWhenClosed + m_tab->height() + height);
}

/* How far the card can come out: its full height, or what fits on the
   display, whichever is smaller. */
int Abc80Window::cardTargetHeight() const {
  int full = m_card->heightForWidth(width());
  QScreen *scr = windowHandle() ? windowHandle()->screen()
                                : QGuiApplication::primaryScreen();
  if (scr) {
    int room = scr->availableGeometry().height() - frameGeometry().height() +
               m_drawer->height() - 8;
    if (room < full)
      full = qMax(room, m_card->heightForWidth(width()) / 3);
  }
  return full;
}

void Abc80Window::toggleCard() {
  m_open = !m_open;
  m_tab->setOpen(m_open);

  if (m_open && m_animation->state() != QAbstractAnimation::Running)
    m_screenHeightWhenClosed = m_screen->height();

  m_animation->stop();
  m_animation->setStartValue(m_drawer->height());
  m_animation->setEndValue(m_open ? cardTargetHeight() : 0);
  m_animation->start();
}
