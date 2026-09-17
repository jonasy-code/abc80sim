/*
 * Qt widget that displays the ABC80 40x24 character screen and
 * translates host keyboard events into ABC80 key codes.
 */
#ifndef ABC80SCREEN_H
#define ABC80SCREEN_H

#include <QWidget>
#include <QImage>

class Abc80Screen : public QWidget
{
    Q_OBJECT

public:
    static const int Columns    = 40;
    static const int Rows       = 24;
    static const int CellWidth  = 18;   /* Font cell size in pixels */
    static const int CellHeight = 20;
    static const int PixelWidth  = Columns * CellWidth;
    static const int PixelHeight = Rows * CellHeight;

    explicit Abc80Screen(QWidget *parent = nullptr);
    ~Abc80Screen() override;

    /* Called (through the C hook screen_write) when video memory changes. */
    void writeVideo(int addr, int value);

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
    int  offsetOf(int row, int col) const;
    void renderCell(int col, int row);
    void renderRowFrom(int col, int row);
    int  translateKey(const QKeyEvent *event) const;

    unsigned char m_video[1024];   /* Copy of the ABC80 video memory   */
    int           m_col[1024];     /* Video address -> column, or -1   */
    int           m_row[1024];     /* Video address -> row, or -1      */
    QImage        m_image;
    bool          m_blinkOn;       /* Inverse video currently shown    */
    int           m_heldKey;       /* Qt key code of the key held down */
};

#endif /* ABC80SCREEN_H */
