#pragma once
#include <QColor>

namespace Palette {
const QColor kBackground(30, 32, 40);
const QColor kPanel(38, 41, 52);
const QColor kEmpty(40, 44, 56);
const QColor kEmptyBorder(62, 68, 86);
const QColor kEdge(96, 104, 128);
const QColor kText(235, 238, 245);
const QColor kDim(160, 166, 180);
const QColor kQuiet(110, 116, 132);
const QColor kFocus(250, 205, 80);     // arrives
const QColor kPath(96, 178, 255);      // gets the CPU
const QColor kFound(70, 200, 110);     // done
const QColor kWarn(240, 150, 60);      // loses the CPU
const QColor kSwitch(128, 132, 146);

inline QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

// One colour per process: A, B, C, ...
inline QColor process(int i)
{
    static const QColor colors[] = {{86, 128, 220}, {226, 120, 70}, {60, 170, 130}, {176, 110, 220}, {214, 170, 50},
                                    {220, 90, 130}, {60, 160, 200}, {140, 170, 70}, {200, 120, 180}, {120, 130, 230}};
    return colors[((i % 10) + 10) % 10];
}

// One colour per scheduler in Compare all
inline QColor lane(int i)
{
    static const QColor colors[] = {{96, 150, 255}, {240, 160, 60}, {176, 124, 246}, {70, 200, 170}, {235, 96, 146}, {200, 200, 90}};
    return colors[((i % 6) + 6) % 6];
}
}
