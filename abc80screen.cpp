#include "abc80screen.h"

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QTimer>

#include <cstdint>
#include <cstring>

extern "C" {
#include "screen.h"
#include "z80.h"
extern uint32_t abc_font[256][20];
}

/*
 * Bridge from the C emulator core to the (single) screen widget.
 */
static Abc80Screen *s_screen = nullptr;

extern "C" void screen_write(int addr, int value) {
  if (s_screen)
    s_screen->writeVideo(addr, value, TSTATE);
}

extern "C" void screen_frame(void) {
  if (s_screen)
    s_screen->startFrame(TSTATE);
}

Abc80Screen::Abc80Screen(QWidget *parent)
    : QWidget(parent), m_image(PixelWidth, PixelHeight, QImage::Format_RGB32),
      m_blinkOn(true), m_heldKey(0), m_frameStart(0), m_beam(0), m_dirty(false),
      m_blinkChanged(false) {
  s_screen = this;

  setFocusPolicy(Qt::StrongFocus);
  setAttribute(Qt::WA_OpaquePaintEvent);
  setMinimumSize(PixelWidth / 2, PixelHeight / 2);

  std::memset(m_video, 0, sizeof m_video);
  std::memset(m_latched, 0, sizeof m_latched);
  std::memset(m_shown, 0xff, sizeof m_shown);
  m_image.fill(Qt::black);

  /*
   * Build the reverse map from the ABC80's interleaved video
   * memory layout to screen coordinates.
   */
  for (int i = 0; i < 1024; i++)
    m_col[i] = m_row[i] = -1;
  for (int r = 0; r < Rows; r++) {
    for (int c = 0; c < Columns; c++) {
      int addr = offsetOf(r, c);
      m_col[addr] = c;
      m_row[addr] = r;
    }
  }

  QTimer *blink = new QTimer(this);
  connect(blink, &QTimer::timeout, this, &Abc80Screen::toggleBlink);
  blink->start(400);
}

Abc80Screen::~Abc80Screen() {
  if (s_screen == this)
    s_screen = nullptr;
}

QSize Abc80Screen::sizeHint() const { return QSize(PixelWidth, PixelHeight); }

/*
 * Offset in video memory of a screen position. The ABC80 stores
 * the screen as 8 blocks of 128 bytes; each block holds 40 bytes
 * from each of three rows (row r, r+8, r+16), then 8 unused bytes.
 */
int Abc80Screen::offsetOf(int row, int col) const {
  return (((row >> 3) * 5) << 3) + ((row & 7) << 7) + col;
}

/*
 * How many cells the beam has sampled at a given time in the frame.
 * Cell c of scanline s is sampled FirstLineTStates + s * LineTStates
 * + c * CellTStates after the frame started.
 */
int Abc80Screen::beamPositionAt(quint64 tstate) const {
  if (tstate <= m_frameStart + FirstLineTStates)
    return 0;
  quint64 t = tstate - m_frameStart - FirstLineTStates;
  int line = int(t / LineTStates);
  if (line >= Scanlines)
    return Cells;
  int rem = int(t % LineTStates);
  int cells =
      (rem + CellTStates - 1) / CellTStates; /* sampled strictly before t */
  if (cells > Columns)
    cells = Columns;
  return line * Columns + cells;
}

/*
 * Latch what the beam sees from the current video memory, from the
 * previous position up to (not including) the given one, and render
 * every scanline that becomes complete.
 */
void Abc80Screen::advanceBeamTo(int position) {
  if (position > Cells)
    position = Cells;
  while (m_beam < position) {
    int line = m_beam / Columns;
    int col = m_beam % Columns;
    m_latched[m_beam] = m_video[offsetOf(line / 10, col)];
    m_beam++;
    if (col == Columns - 1)
      renderLine(line);
  }
}

/*
 * Draw one scanline into the image from the latched cell values.
 * Graphics mode is selected by control characters earlier on the
 * same line: codes 17-23 (0x11-0x17) switch graphics on and 1-7 switch
 * it off, bit 7 ignored. Other control codes, notably 0, change
 * nothing; demos use 0 as an empty cell inside graphics.
 */
void Abc80Screen::renderLine(int line) {
  const unsigned char *cells = &m_latched[line * Columns];
  unsigned char *shown = &m_shown[line * Columns];

  if (!m_blinkChanged && std::memcmp(cells, shown, Columns) == 0)
    return; /* Unchanged since last frame */
  std::memcpy(shown, cells, Columns);
  m_dirty = true;

  const int glyphRow = (line % 10) * 2; /* Font is 2 image rows per scanline */
  QRgb *img0 = reinterpret_cast<QRgb *>(m_image.scanLine(line * 2));
  QRgb *img1 = reinterpret_cast<QRgb *>(m_image.scanLine(line * 2 + 1));

  int gmode = 0;
  for (int col = 0; col < Columns; col++) {
    unsigned char cc = cells[col];
    int code = cc & 0x7f;
    if (code >= 0x01 && code <= 0x07)
      gmode = 0; /* Text mode */
    else if (code >= 0x11 && code <= 0x17)
      gmode = 1; /* Graphics mode */
    const uint32_t *glyph = abc_font[(cc & 0x7f) + (gmode ? 0x80 : 0)];

    /*
     * Bit 7 makes a character blink by alternating between normal
     * and inverse video (the ROM's cursor is a space with bit 7
     * set). Control characters are non-printing and stay blank
     * even with bit 7 set, as on the real machine.
     */
    bool control = (cc & 0x7f) < 0x20;
    bool inverse = !control && (cc & 0x80) && m_blinkOn;
    const QRgb fg = inverse ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
    const QRgb bg = inverse ? qRgb(255, 255, 255) : qRgb(0, 0, 0);

    uint32_t bits0 = glyph[glyphRow], bits1 = glyph[glyphRow + 1];
    QRgb *p0 = img0 + col * CellWidth, *p1 = img1 + col * CellWidth;
    for (int x = 0; x < CellWidth; x++) {
      const uint32_t mask = 1u << (CellWidth - 1 - x);
      p0[x] = (bits0 & mask) ? fg : bg;
      p1[x] = (bits1 & mask) ? fg : bg;
    }
  }
}

void Abc80Screen::writeVideo(int addr, int value, quint64 tstate) {
  if (addr < 0 || addr >= 1024)
    return;
  if (m_row[addr] >= 0)
    advanceBeamTo(beamPositionAt(tstate));
  m_video[addr] = static_cast<unsigned char>(value);
}

/*
 * A new frame begins: finish the previous one with whatever is in
 * video memory now, show it, and start the beam over.
 */
void Abc80Screen::startFrame(quint64 tstate) {
  advanceBeamTo(Cells);
  if (m_dirty) {
    update();
    m_dirty = false;
  }
  m_blinkChanged = false;
  m_frameStart = tstate;
  m_beam = 0;
}

/*
 * Flip the state of the inverse video (blinking) characters; the
 * change shows from the next frame on.
 */
void Abc80Screen::toggleBlink() {
  m_blinkOn = !m_blinkOn;
  m_blinkChanged = true;
}

/*
 * Scale the 720x480 image to fit the widget, keeping the aspect
 * ratio and using whole pixels where possible.
 */
void Abc80Screen::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.fillRect(rect(), Qt::black);

  int scaleX = width() / PixelWidth;
  int scaleY = height() / PixelHeight;
  int scale = qMin(scaleX, scaleY);

  QRect target;
  if (scale >= 1) {
    target = QRect(0, 0, PixelWidth * scale, PixelHeight * scale);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
  } else {
    QSize s = m_image.size().scaled(size(), Qt::KeepAspectRatio);
    target = QRect(QPoint(0, 0), s);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  }
  target.moveCenter(rect().center());
  p.drawImage(target, m_image);
}

/*
 * Translate a host key event to an ABC80 key code, or -1 if the key
 * has no meaning on the ABC80.
 *
 * The ABC80 uses the Swedish 7-bit variant of ASCII where the
 * bracket characters are replaced by Å, Ä, Ö, etc.
 */
int Abc80Screen::translateKey(const QKeyEvent *event) const {
  switch (event->key()) {
  case Qt::Key_Left:
    return 8;
  case Qt::Key_Right:
    return 9;
  case Qt::Key_Backspace:
    return 8;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    return 13;
  case Qt::Key_Escape:
    return 27;
  case Qt::Key_Delete:
    return 127;
  default:
    break;
  }

  /* Control-letter combinations. On macOS Qt reports the physical Ctrl
     key as Meta; Cmd is left to the application's own shortcuts. */
#ifdef Q_OS_MACOS
  const Qt::KeyboardModifier ctrl = Qt::MetaModifier;
#else
  const Qt::KeyboardModifier ctrl = Qt::ControlModifier;
#endif
  if (event->modifiers() & ctrl) {
    int k = event->key();
    if (k >= Qt::Key_A && k <= Qt::Key_Z)
      return k - Qt::Key_A + 1;
    return -1;
  }

  QString text = event->text();
  if (text.isEmpty())
    return -1;

  QChar ch = text.at(0);
  switch (ch.unicode()) {
  case 0x00C9:
    return '@'; /* É */
  case 0x00C5:
    return ']'; /* Å */
  case 0x00C4:
    return '['; /* Ä */
  case 0x00D6:
    return '\\'; /* Ö */
  case 0x00DC:
    return '^'; /* Ü */
  case 0x00E9:
    return '`'; /* é */
  case 0x00E5:
    return '}'; /* å */
  case 0x00E4:
    return '{'; /* ä */
  case 0x00F6:
    return '|'; /* ö */
  case 0x00FC:
    return '~'; /* ü */
  default:
    break;
  }

  if (ch.unicode() < 0x80)
    return ch.unicode();
  return -1;
}

void Abc80Screen::keyPressEvent(QKeyEvent *event) {
  if (event->isAutoRepeat())
    return;

  int code = translateKey(event);
  if (code < 0) {
    QWidget::keyPressEvent(event);
    return;
  }
  m_heldKey = event->key();
  emit keyPressed(code);
}

void Abc80Screen::keyReleaseEvent(QKeyEvent *event) {
  if (event->isAutoRepeat())
    return;

  if (event->key() == m_heldKey) {
    m_heldKey = 0;
    emit keyReleased();
  }
}
