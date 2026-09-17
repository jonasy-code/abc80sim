#include "abc80screen.h"

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QTimer>

#include <cstdint>
#include <cstring>

extern "C" {
#include "screen.h"
extern uint32_t abc_font[256][20];
}

/*
 * Bridge from the C emulator core to the (single) screen widget.
 */
static Abc80Screen *s_screen = nullptr;

extern "C" void screen_write(int addr, int value)
{
    if (s_screen)
        s_screen->writeVideo(addr, value);
}

extern "C" void sound_beep(void)
{
    QApplication::beep();
}


Abc80Screen::Abc80Screen(QWidget *parent)
    : QWidget(parent),
      m_image(PixelWidth, PixelHeight, QImage::Format_RGB32),
      m_blinkOn(true),
      m_heldKey(0)
{
    s_screen = this;

    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(PixelWidth / 2, PixelHeight / 2);

    std::memset(m_video, 0, sizeof m_video);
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

Abc80Screen::~Abc80Screen()
{
    if (s_screen == this)
        s_screen = nullptr;
}

QSize Abc80Screen::sizeHint() const
{
    return QSize(PixelWidth, PixelHeight);
}

/*
 * Offset in video memory of a screen position. The ABC80 stores
 * the screen as 8 blocks of 128 bytes; each block holds 40 bytes
 * from each of three rows (row r, r+8, r+16), then 8 unused bytes.
 */
int Abc80Screen::offsetOf(int row, int col) const
{
    return (((row >> 3) * 5) << 3) + ((row & 7) << 7) + col;
}

/*
 * Draw one character cell into the backing image.
 */
void Abc80Screen::renderCell(int col, int row)
{
    /*
     * Graphics mode is selected by control characters earlier on the
     * same row: codes 0x10-0x17 switch graphics on, 0x00-0x07 off.
     */
    int gmode = 0;
    for (int gx = 0; gx < col; gx++) {
        unsigned char cc = m_video[offsetOf(row, gx)];
        if ((cc & 0x68) == 0)
            gmode = cc & 0x10;
    }

    unsigned char cc = m_video[offsetOf(row, col)];
    const uint32_t *glyph = abc_font[(cc & 0x7f) + (gmode ? 0x80 : 0)];

    bool inverse = (cc & 0x80) && m_blinkOn;
    const QRgb fg = inverse ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
    const QRgb bg = inverse ? qRgb(255, 255, 255) : qRgb(0, 0, 0);

    for (int y = 0; y < CellHeight; y++) {
        QRgb *line = reinterpret_cast<QRgb *>(m_image.scanLine(row * CellHeight + y))
                     + col * CellWidth;
        uint32_t bits = glyph[y];
        for (int x = 0; x < CellWidth; x++) {
            line[x] = (bits & (1u << (CellWidth - 1))) ? fg : bg;
            bits <<= 1;
        }
    }
}

void Abc80Screen::renderRowFrom(int col, int row)
{
    for (int c = col; c < Columns; c++)
        renderCell(c, row);
}

void Abc80Screen::writeVideo(int addr, int value)
{
    if (addr < 0 || addr >= 1024)
        return;

    int col = m_col[addr];
    int row = m_row[addr];
    if (row < 0)
        return;                 /* Unused byte in the video memory */

    unsigned char old = m_video[addr];
    m_video[addr] = static_cast<unsigned char>(value);

    if ((old & 0x78) == 0 || (value & 0x78) == 0) {
        /* A graphics control character changed; rest of row is affected. */
        renderRowFrom(col, row);
    } else {
        renderCell(col, row);
    }
    update();
}

/*
 * Flip the state of all characters with the inverse video bit set.
 */
void Abc80Screen::toggleBlink()
{
    m_blinkOn = !m_blinkOn;

    bool any = false;
    for (int r = 0; r < Rows; r++) {
        for (int c = 0; c < Columns; c++) {
            if (m_video[offsetOf(r, c)] & 0x80) {
                renderCell(c, r);
                any = true;
            }
        }
    }
    if (any)
        update();
}

/*
 * Scale the 720x480 image to fit the widget, keeping the aspect
 * ratio and using whole pixels where possible.
 */
void Abc80Screen::paintEvent(QPaintEvent *)
{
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
int Abc80Screen::translateKey(const QKeyEvent *event) const
{
    switch (event->key()) {
    case Qt::Key_Left:      return 8;
    case Qt::Key_Right:     return 9;
    case Qt::Key_Backspace: return 8;
    case Qt::Key_Return:
    case Qt::Key_Enter:     return 13;
    case Qt::Key_Escape:    return 27;
    case Qt::Key_Delete:    return 127;
    default:
        break;
    }

    /* Control-letter combinations (Ctrl or, on macOS, Cmd). */
    if (event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) {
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
    case 0x00C9: return '@';    /* É */
    case 0x00C5: return ']';    /* Å */
    case 0x00C4: return '[';    /* Ä */
    case 0x00D6: return '\\';   /* Ö */
    case 0x00DC: return '^';    /* Ü */
    case 0x00E9: return '`';    /* é */
    case 0x00E5: return '}';    /* å */
    case 0x00E4: return '{';    /* ä */
    case 0x00F6: return '|';    /* ö */
    case 0x00FC: return '~';    /* ü */
    default:
        break;
    }

    if (ch.unicode() < 0x80)
        return ch.unicode();
    return -1;
}

void Abc80Screen::keyPressEvent(QKeyEvent *event)
{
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

void Abc80Screen::keyReleaseEvent(QKeyEvent *event)
{
    if (event->isAutoRepeat())
        return;

    if (event->key() == m_heldKey) {
        m_heldKey = 0;
        emit keyReleased();
    }
}
