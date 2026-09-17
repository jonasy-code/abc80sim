/*
 * Drives the emulated ABC80: loads ROMs, runs the Z80 in time slices
 * from the Qt event loop and feeds it keyboard input.
 */
#ifndef ABC80MACHINE_H
#define ABC80MACHINE_H

#include <QObject>
#include <QString>
#include <QTimer>

class Abc80Machine : public QObject
{
    Q_OBJECT

public:
    /*
     * The ABC80 raised a non maskable interrupt every 20 ms (50 Hz)
     * from the video circuitry. The Z80A ran at 3 MHz; the core does
     * not count T-states, so we approximate the CPU speed with a
     * fixed number of instructions per frame.
     */
    static const int FrameMilliseconds    = 20;
    static const int InstructionsPerFrame = 12000;

    explicit Abc80Machine(QObject *parent = nullptr);

    /* Load a raw 16K ROM image (the BASIC interpreter) at address 0. */
    bool loadBinary(const QString &path, QString *error);
    /* Load an Intel-hex file into memory. */
    bool loadHex(const QString &path, QString *error);

    void reset();
    void start();
    void stop();

public slots:
    void keyPressed(int code);
    void keyReleased();

private slots:
    void frame();

private:
    QTimer m_timer;
    int    m_keyCode;
};

#endif /* ABC80MACHINE_H */
