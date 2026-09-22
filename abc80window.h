/*
 * Main window: the ABC80 screen with the error code card underneath.
 *
 * The real ABC80 had a plastic card under the keyboard listing the
 * meaning of the numeric error codes; you pulled it out towards you
 * to read it. Here a tab below the screen slides out a scan of that
 * card.
 */
#ifndef ABC80WINDOW_H
#define ABC80WINDOW_H

#include <QImage>
#include <QScrollArea>
#include <QWidget>

class Abc80Screen;
class QPropertyAnimation;

/* The visible edge of the card: click to pull it out or push it back. */
class CardTab : public QWidget {
  Q_OBJECT
public:
  explicit CardTab(QWidget *parent = nullptr);
  void setOpen(bool open);
  QSize sizeHint() const override;
signals:
  void clicked();

protected:
  void paintEvent(QPaintEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;

private:
  bool m_open;
};

/* The card itself: a straightened photo of the original, scaled to the
   width of the drawer. */
class CardView : public QWidget {
  Q_OBJECT
public:
  explicit CardView(const QImage &card, QWidget *parent = nullptr);
  int heightForWidth(int width) const override;
  bool hasHeightForWidth() const override { return true; }
  QSize sizeHint() const override;

protected:
  void paintEvent(QPaintEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;

private:
  QImage m_card;
};

class Abc80Window : public QWidget {
  Q_OBJECT
  Q_PROPERTY(int drawerHeight READ drawerHeight WRITE setDrawerHeight)

public:
  explicit Abc80Window(QWidget *parent = nullptr);

  Abc80Screen *screen() const { return m_screen; }

  int drawerHeight() const;
  void setDrawerHeight(int height);

signals:
  /* The user asked for a machine reset (Machine menu, Ctrl/Cmd+R). */
  void resetRequested();

public slots:
  void toggleCard();

private:
  int cardTargetHeight() const;

  Abc80Screen *m_screen;
  CardTab *m_tab;
  QScrollArea *m_drawer;
  CardView *m_card;
  QPropertyAnimation *m_animation;
  bool m_open;
  int m_screenHeightWhenClosed;
};

#endif /* ABC80WINDOW_H */
