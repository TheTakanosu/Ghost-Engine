#include "volumescale.h"

#include <QSettings>
#include <array>
#include <cmath>

namespace volumescale {

namespace {

constexpr int kPoints = 7;
constexpr std::array<double, kPoints> kBar = {1, 5, 10, 25, 50, 75, 100};
constexpr std::array<double, kPoints> kDecibels = {-54, -43, -36, -25.5, -15, -6.5, 0};

// Through the points above, smooth and never turning back (Fritsch-Carlson).
double decibels(double bar)
{
    std::array<double, kPoints> width{}, slope{}, tangent{};
    for (int i = 0; i < kPoints - 1; ++i) {
        width[i] = kBar[i + 1] - kBar[i];
        slope[i] = (kDecibels[i + 1] - kDecibels[i]) / width[i];
    }
    tangent[0] = slope[0];
    tangent[kPoints - 1] = slope[kPoints - 2];
    for (int i = 1; i < kPoints - 1; ++i) {
        const double a = 2 * width[i] + width[i - 1];
        const double b = width[i] + 2 * width[i - 1];
        tangent[i] = (a + b) / (a / slope[i - 1] + b / slope[i]);
    }
    int i = 0;
    while (i < kPoints - 2 && bar > kBar[i + 1])
        ++i;
    const double u = (bar - kBar[i]) / width[i];
    const double v = 1 - u;
    return (1 + 2 * u) * v * v * kDecibels[i] + u * v * v * width[i] * tangent[i] +
           u * u * (3 - 2 * u) * kDecibels[i + 1] - u * u * v * width[i] * tangent[i + 1];
}

// The share of the sound let through, 0 to 1, for a bar at 1 to 100: halfway
// between that and an exponential.
double gain(double bar)
{
    const double even = std::expm1(2.5 * bar / 100) / std::expm1(2.5);
    return (even + std::pow(10, decibels(bar) / 20)) / 2;
}

} // namespace

double toMpv(double bar)
{
    if (bar <= 0)
        return 0;
    if (bar >= 100)
        return bar;
    if (bar < 1)
        return bar * toMpv(1);
    return 100 * std::cbrt(gain(bar));
}

double toBar(double mpv)
{
    if (mpv <= 0)
        return 0;
    if (mpv >= 100)
        return mpv;
    double low = 0, high = 100;
    for (int i = 0; i < 40; ++i) {
        const double middle = (low + high) / 2;
        (toMpv(middle) < mpv ? low : high) = middle;
    }
    return (low + high) / 2;
}

bool louder()
{
    return QSettings().value("playback/louder", false).toBool();
}

int most()
{
    return louder() ? 130 : 100;
}

double step(double bar, int steps)
{
    for (; steps > 0; --steps)
        bar += bar < 10 ? 2 : 5;
    for (; steps < 0; ++steps)
        bar -= bar <= 10 ? 2 : 5;
    return qBound(0.0, bar, double(most()));
}

} // namespace volumescale
