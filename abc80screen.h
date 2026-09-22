/*
 * Qt widget that displays the ABC80 40x24 character screen and
 * translates host keyboard events into ABC80 key codes.
 *
 * The display is emulated the way a CRT sees it: the beam sweeps the
 * 240 visible scanlines of a frame at a fixed rate relative to the
 * 50 Hz NMI, and the character code of each cell is sampled from
 * video memory each time the beam passes it. A program that rewrites
 * video memory in step with the beam can therefore show different
 * characters on different scanlines of the same cell, which some
 * demos use to get scanline-resolution graphics.
 */
#ifndef ABC80SCREEN_H
#define ABC80SCREEN_H

#include <QImage>
#include <QWidget>

class Abc80Screen : public QWidget {
  Q_OBJECT

public:
  static const int Columns = 40;
  static const int Rows = 24;
  static const int CellWidth = 18; /* Font cell size in pixels */
  static const int CellHeight = 20;
  static const int PixelWidth = Columns * CellWidth;
  static const int PixelHeight = Rows * CellHeight;

  explicit Abc80Screen(QWidget *parent = nullptr);
  ~Abc80Screen() override;

  /* Called (through the C hook screen_write) when video memory changes,
     with the T-state count at which the write happened. */
  void writeVideo(int addr, int value, quint64 tstate);

  /* Called (through the C hook screen_frame) when a frame starts. */
  void startFrame(quint64 tstate);

  QSize sizeHint() const override;

signals:
  /* An ABC80 key code (0 - 127) was pressed. */
  void keyPressed(int code);
  /* The most recently pressed key was released. */
  void keyReleased();

protected:
  void paintEvent(QPaintEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;
  void keyReleaseEvent(QKeyEvent *event) override;

private slots:
  void toggleBlink();

private:
  static const int Scanlines = Rows * 10;   /* Visible lines per frame  */
  static const int LineTStates = 192;       /* 64 us at 3 MHz           */
  static const int CellTStates = 3;         /* 1 us per character       */
  static const int FirstLineTStates = 9240; /* NMI to first visible line */
  static const int Cells = Scanlines * Columns;

  int offsetOf(int row, int col) const;
  int beamPositionAt(quint64 tstate) const;
  void advanceBeamTo(int position);
  void renderLine(int line);
  int translateKey(const QKeyEvent *event) const;

  unsigned char m_video[1024]; /* Current contents of video memory   */
  int m_col[1024];             /* Video address -> column, or -1     */
  int m_row[1024];             /* Video address -> row, or -1        */
  QImage m_image;
  bool m_blinkOn; /* Inverse video currently shown      */
  int m_heldKey;  /* Qt key code of the key held down   */

  quint64 m_frameStart;           /* T-state count when the frame began */
  int m_beam;                     /* Cells latched so far this frame    */
  unsigned char m_latched[Cells]; /* What the beam saw, line by line    */
  unsigned char m_shown[Cells];   /* What is currently in the image     */
  bool m_dirty;                   /* Image changed since last repaint   */
  bool m_blinkChanged;
};

#endif /* ABC80SCREEN_H */
