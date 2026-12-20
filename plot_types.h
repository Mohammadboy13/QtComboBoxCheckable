#ifndef PLOT_TYPES_H
#define PLOT_TYPES_H

#include <QString>
#include <QColor>
#include <QSettings>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <cmath>
#include <vector>
#include <algorithm>

inline int plotTextWidth(const QFontMetrics &fm, const QString &s)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 11, 0)
    return fm.horizontalAdvance(s);
#else
    return fm.width(s);
#endif
}

class PlotFrequency {
public:

    enum class Hertz {
        Invalid = -1,
        UnitHz  = 0,
        UnitKHz = 1,
        UnitMHz = 2,
        UnitGHz = 3
    };

    PlotFrequency() : m_hz(-1.0) {}
    PlotFrequency(const PlotFrequency &o) : m_hz(o.m_hz) {}
    PlotFrequency(double hz) : m_hz(hz) {}

    bool operator<(const PlotFrequency &o) const { return m_hz < o.m_hz; }
    bool operator>(const PlotFrequency &o) const { return m_hz > o.m_hz; }
    bool operator<=(const PlotFrequency &o) const { return m_hz <= o.m_hz; }
    bool operator>=(const PlotFrequency &o) const { return m_hz >= o.m_hz; }
    bool operator<(double o) const { return m_hz < o; }
    bool operator>(double o) const { return m_hz > o; }

    PlotFrequency &operator=(float f)  { m_hz = f; return *this; }
    PlotFrequency &operator=(double f) { m_hz = f; return *this; }
    PlotFrequency &operator=(const PlotFrequency &o) { m_hz = o.m_hz; return *this; }
    operator double() const { return m_hz; }

    bool operator==(const PlotFrequency &o) const { return m_hz == o.m_hz; }
    bool operator!=(const PlotFrequency &o) const { return !(*this == o); }

    PlotFrequency &operator+=(const PlotFrequency &o) { m_hz += o.m_hz; return *this; }
    PlotFrequency &operator+=(double o) { m_hz += o; return *this; }
    PlotFrequency &operator-=(const PlotFrequency &o) { m_hz -= o.m_hz; return *this; }
    PlotFrequency &operator-=(double o) { m_hz -= o; return *this; }
    PlotFrequency operator+(const PlotFrequency &o) const { return PlotFrequency(m_hz + o.m_hz); }
    PlotFrequency operator+(double o) const { return PlotFrequency(m_hz + o); }
    PlotFrequency operator-(const PlotFrequency &o) const { return PlotFrequency(m_hz - o.m_hz); }
    PlotFrequency operator-(double o) const { return PlotFrequency(m_hz - o); }
    PlotFrequency operator*(double k) const { return PlotFrequency(m_hz * k); }
    PlotFrequency operator/(double k) const { return PlotFrequency(m_hz / k); }

    double Val() const { return m_hz; }

    double asHz() const { return m_hz; }
    void set(double hz) { m_hz = hz; }

    void Set(double f, Hertz h)
    {
        switch (h) {
        case Hertz::UnitHz:  m_hz = f; break;
        case Hertz::UnitKHz: m_hz = f * 1.0e3; break;
        case Hertz::UnitMHz: m_hz = f * 1.0e6; break;
        case Hertz::UnitGHz: m_hz = f * 1.0e9; break;
        default:  m_hz = f; break;
        }
    }

    void Clamp(PlotFrequency minF, PlotFrequency maxF)
    {
        if (m_hz < minF.m_hz) m_hz = minF.m_hz;
        if (m_hz > maxF.m_hz) m_hz = maxF.m_hz;
    }

    Hertz GetUnits() const
    {
        const double a = std::fabs(m_hz);
        if (a < 1.0e3) return Hertz::UnitHz;
        if (a < 1.0e6) return Hertz::UnitKHz;
        if (a < 1.0e9) return Hertz::UnitMHz;
        return Hertz::UnitGHz;
    }

    QString GetUnitString() const
    {
        switch (GetUnits()) {
        case Hertz::UnitHz:  return QStringLiteral("Hz");
        case Hertz::UnitKHz: return QStringLiteral("kHz");
        case Hertz::UnitMHz: return QStringLiteral("MHz");
        case Hertz::UnitGHz: return QStringLiteral("GHz");
        default:  return QStringLiteral("Hz");
        }
    }


    QString GetFreqString() const
    {
        QString s;
        createSimpleString(s);
        return s;
    }

    QString GetFreqString(int precision, bool units) const
    {
        QString s;
        createComplexString(s, precision, units);
        return s;
    }

    QString GetFreqString_v2() const
    {
        QString s;
        createSimpleStringV2(s);
        return s;
    }

    static bool IsValidFreqString(QString str, PlotFrequency &f)
    {
        str.remove(QLatin1Char(' '));
        if (str.isEmpty())
            return false;

        int ix = 0;
        for (; ix < str.length(); ++ix) {
            if (!str[ix].isDigit() && str[ix] != QLatin1Char('.'))
                break;
        }
        const QString number = str.left(ix);
        QString unit_str;
        if (ix == str.length())
            unit_str = f.GetUnitString().toLower();
        else
            unit_str = str.right(str.length() - ix).toLower();

        bool ok = false;
        const double val = number.toDouble(&ok);
        if (!ok)
            return false;

        struct Map { const char *s; Hertz h; };
        static const Map map[] = {
            {"h", Hertz::UnitHz}, {"hz", Hertz::UnitHz},
            {"k", Hertz::UnitKHz}, {"kh", Hertz::UnitKHz}, {"khz", Hertz::UnitKHz},
            {"m", Hertz::UnitMHz}, {"mh", Hertz::UnitMHz}, {"mhz", Hertz::UnitMHz},
            {"g", Hertz::UnitGHz}, {"gh", Hertz::UnitGHz}, {"ghz", Hertz::UnitGHz}
        };
        for (const Map &m : map) {
            if (unit_str == QLatin1String(m.s)) {
                f.Set(val, m.h);
                return true;
            }
        }

        f.Set(val, Hertz::UnitHz);
        return true;
    }

private:
    double m_hz;

    void createSimpleString(QString &s) const
    {
        bool neg = false;
        double freq = m_hz;
        if (freq < 0.0) { neg = true; freq = -freq; }
        const char *sign = neg ? "-" : "";
        if (freq < 1.0e3)
            s = QString::asprintf("%s%.6f Hz", sign, freq);
        else if (freq < 1.0e6)
            s = QString::asprintf("%s%.6f kHz", sign, freq * 1.0e-3);
        else if (freq < 1.0e9)
            s = QString::asprintf("%s%.6f MHz", sign, freq * 1.0e-6);
        else
            s = QString::asprintf("%s%.6f GHz", sign, freq * 1.0e-9);
    }

    void createSimpleStringV2(QString &s) const
    {
        bool neg = false;
        double freq = m_hz;
        if (freq < 0.0) { neg = true; freq = -freq; }
        const char *sign = neg ? "-" : "";
        if (freq < 1.0e3)
            s = QString::asprintf("%s%.3f Hz", sign, freq);
        else if (freq < 1.0e6)
            s = QString::asprintf("%s%.3f kHz", sign, freq * 1.0e-3);
        else if (freq < 1.0e9)
            s = QString::asprintf("%s%.3f MHz", sign, freq * 1.0e-6);
        else
            s = QString::asprintf("%s%.3f GHz", sign, freq * 1.0e-9);
    }

    void createComplexString(QString &s, int precision, bool units) const
    {
        bool neg = false;
        double freq = m_hz;
        if (freq < 0.0) { neg = true; freq = -freq; }
        const char *sign = neg ? "-" : "";
        const char *uHz  = units ? " Hz"  : "";
        const char *uK   = units ? " kHz" : "";
        const char *uM   = units ? " MHz" : "";
        const char *uG   = units ? " GHz" : "";
        if (freq < 1.0e3)
            s = QString::asprintf("%s%.*lf%s", sign, precision, freq, uHz);
        else if (freq < 1.0e6)
            s = QString::asprintf("%s%.*lf%s", sign, precision, freq * 1.0e-3, uK);
        else if (freq < 1.0e9)
            s = QString::asprintf("%s%.*lf%s", sign, precision, freq * 1.0e-6, uM);
        else
            s = QString::asprintf("%s%.*lf%s", sign, precision, freq * 1.0e-9, uG);
    }
};

enum class PlotAmpUnits {
    DBM  = 0,
    DBMV = 1,
    DBUV = 2,
    MV   = 3
};

static const int kPlotAmpUnitCount = 4;

inline const char *plotAmpUnitString(PlotAmpUnits u)
{
    switch (u) {
    case PlotAmpUnits::DBM:  return "dBm";
    case PlotAmpUnits::DBMV: return "dBmV";
    case PlotAmpUnits::DBUV: return "dBuV";
    case PlotAmpUnits::MV:   return "mV";
    }
    return "dBm";
}

inline double plotUnitConvert(double in, PlotAmpUnits unitIn, PlotAmpUnits unitOut)
{
    if (unitIn == unitOut)
        return in;

    double dbm = in;
    switch (unitIn) {
    case PlotAmpUnits::DBM:  dbm = in; break;
    case PlotAmpUnits::DBMV: dbm = in - 46.9897; break;
    case PlotAmpUnits::DBUV: dbm = in - 106.9897; break;
    case PlotAmpUnits::MV:   dbm = 20.0 * std::log10(in) - 46.9897; break;
    }
    switch (unitOut) {
    case PlotAmpUnits::DBM:  return dbm;
    case PlotAmpUnits::DBMV: return dbm + 46.9897;
    case PlotAmpUnits::DBUV: return dbm + 106.9897;
    case PlotAmpUnits::MV:   return std::pow(10.0, (dbm + 46.9897) / 20.0);
    }
    return dbm;
}

class PlotAmplitude {
public:
    PlotAmplitude(double a = 0.0, PlotAmpUnits u = PlotAmpUnits::DBM)
        : m_val(a), m_units(u) {}
    PlotAmplitude(const PlotAmplitude &o)
        : m_val(o.m_val), m_units(o.m_units) {}

    operator double() const { return m_val; }

    void Load(const QSettings &s, const QString &key)
    {
        *this = PlotAmplitude(s.value(key, Val()).toDouble(),
                              static_cast<PlotAmpUnits>(s.value(key + QStringLiteral("Units"),
                                                                int(Units())).toInt()));
    }
    void Save(QSettings &s, const QString &key) const
    {
        s.setValue(key, Val());
        s.setValue(key + QStringLiteral("Units"), int(Units()));
    }

    bool operator<(const PlotAmplitude &o) const
    {
        return Val() < plotUnitConvert(o.Val(), o.Units(), Units());
    }
    bool operator>(const PlotAmplitude &o) const
    {
        return Val() > plotUnitConvert(o.Val(), o.Units(), Units());
    }
    PlotAmplitude &operator=(const PlotAmplitude &o)
    {
        m_val = o.m_val;
        m_units = o.m_units;
        return *this;
    }
    bool operator==(const PlotAmplitude &o) const
    {
        return m_val == o.m_val && m_units == o.m_units;
    }
    bool operator!=(const PlotAmplitude &o) const { return !(*this == o); }
    PlotAmplitude &operator+=(double v) { m_val += v; return *this; }
    PlotAmplitude &operator-=(double v) { m_val -= v; return *this; }
    PlotAmplitude operator+(const PlotAmplitude &o) const
    {
        return PlotAmplitude(m_val + plotUnitConvert(o.m_val, o.m_units, m_units), m_units);
    }
    PlotAmplitude operator-(const PlotAmplitude &o) const
    {
        return PlotAmplitude(m_val - plotUnitConvert(o.m_val, o.m_units, m_units), m_units);
    }
    PlotAmplitude operator*(double k) const { return PlotAmplitude(m_val * k, m_units); }

    bool IsLogScale() const { return m_units != PlotAmpUnits::MV; }

    double Val() const { return m_val; }
    PlotAmpUnits Units() const { return m_units; }
    void set(double v) { m_val = v; }
    void setUnits(PlotAmpUnits u) { m_units = u; }

    void Clamp(PlotAmplitude minA, PlotAmplitude maxA)
    {
        const double lo = plotUnitConvert(minA.Val(), minA.Units(), Units());
        const double hi = plotUnitConvert(maxA.Val(), maxA.Units(), Units());
        if (m_val < lo) m_val = lo;
        if (m_val > hi) m_val = hi;
    }


    PlotAmplitude Convert(const PlotAmplitude &other) const
    {
        return PlotAmplitude(plotUnitConvert(Val(), Units(), other.Units()), other.Units());
    }
    void ConvertTo(const PlotAmplitude &other)
    {
        m_val = Convert(other).Val();
    }
    PlotAmplitude ConvertToUnits(PlotAmpUnits newUnits) const
    {
        return PlotAmplitude(plotUnitConvert(Val(), Units(), newUnits), newUnits);
    }

    QString GetString() const
    {
        return QString::asprintf("%.3f ", m_val) + QLatin1String(plotAmpUnitString(m_units));
    }
    QString GetValueString() const
    {
        return QString::asprintf("%.3f ", m_val);
    }
    QString GetValueString(int decimals) const
    {
        return QString::number(m_val, 'f', decimals) + QLatin1Char(' ');
    }
    QString GetValueString_v2() const
    {
        return QString::asprintf("%.1f ", m_val);
    }

    QString GetString(int decimals) const
    {
        return QString::number(m_val, 'f', decimals)
                + QLatin1Char(' ')
                + QLatin1String(plotAmpUnitString(m_units));
    }

private:
    double m_val;
    PlotAmpUnits m_units;
};

enum class PlotTimeUnit {
    InvUnit = -1,
    Microsecond = 0,
    Millisecond,
    Second
};

static const double kPlotTimeEpsilon = 1.0e-6;

class PlotTime {
public:
    explicit PlotTime(double t = 0.0) : m_sec(t) {}
    PlotTime(const PlotTime &o) : m_sec(o.m_sec), m_min(o.m_min), m_max(o.m_max) {}
    PlotTime(double t, PlotTimeUnit tu)
    {
        Set(t, tu);
    }
    PlotTime(double t, PlotTimeUnit tu, double minSec, double maxSec)
        : m_min(minSec), m_max(maxSec)
    {
        Set(t, tu);
    }

    PlotTime &operator=(double t) { m_sec = t; return *this; }
    PlotTime &operator=(const PlotTime &o) { m_sec = o.m_sec; return *this; }
    operator double() const { return m_sec; }

    bool operator==(const PlotTime &o) const
    {
        return std::fabs(m_sec - o.m_sec) < kPlotTimeEpsilon;
    }
    bool operator!=(const PlotTime &o) const { return !(*this == o); }
    bool operator<(const PlotTime &o) const { return m_sec < o.m_sec; }
    bool operator>(const PlotTime &o) const { return m_sec > o.m_sec; }

    double Val() const { return m_sec; }

    double ChangeUnit(PlotTimeUnit tu) const
    {
        switch (tu) {
        case PlotTimeUnit::Second:      return m_sec;
        case PlotTimeUnit::Millisecond: return m_sec * 1.0e3;
        case PlotTimeUnit::Microsecond: return m_sec * 1.0e6;
        default: return m_sec;
        }
    }

    void Set(double t, PlotTimeUnit u)
    {
        switch (u) {
        case PlotTimeUnit::Microsecond: m_sec = t * 1.0e-6; break;
        case PlotTimeUnit::Millisecond: m_sec = t * 1.0e-3; break;
        case PlotTimeUnit::Second:      m_sec = t; break;
        default: m_sec = t; break;
        }
        setClamp();
    }

    void Clamp(double minSeconds, double maxSeconds)
    {
        m_min = minSeconds;
        m_max = maxSeconds;
    }
    void setClamp()
    {
        if (m_sec < m_min) m_sec = m_min;
        if (m_sec > m_max) m_sec = m_max;
    }

    PlotTimeUnit GetUnits() const
    {
        const double a = std::fabs(m_sec);
        if (a < 1.0e-3) return PlotTimeUnit::Microsecond;
        if (a < 1.0)    return PlotTimeUnit::Millisecond;
        return PlotTimeUnit::Second;
    }

    QString GetUnitString() const
    {
        switch (GetUnits()) {
        case PlotTimeUnit::Microsecond: return QStringLiteral("us");
        case PlotTimeUnit::Millisecond: return QStringLiteral("ms");
        case PlotTimeUnit::Second:      return QStringLiteral("s");
        default: return QStringLiteral("s");
        }
    }

    QString GetTimeString() const
    {
        QString s;
        createSimpleString(s);
        return s;
    }
    QString GetString() const
    {
        if (m_sec < 1.0)
            return QString::asprintf("%.3f ms", m_sec * 1.0e3);
        return QString::asprintf("%f s", m_sec);
    }

    static bool IsValidTimeString(QString str, PlotTime &t)
    {
        str.remove(QLatin1Char(' '));
        if (str.isEmpty())
            return false;
        int ix = 0;
        for (; ix < str.length(); ++ix) {
            if (!str[ix].isDigit() && str[ix] != QLatin1Char('.'))
                break;
        }
        const QString number = str.left(ix);
        QString unit_str;
        if (ix == str.length())
            unit_str = t.GetUnitString().toLower();
        else
            unit_str = str.right(str.length() - ix).toLower();

        bool ok = false;
        const double valu = number.toDouble(&ok);
        if (!ok)
            return false;

        if (unit_str == QLatin1String("us") || unit_str == QLatin1String("u"))
            t.Set(valu, PlotTimeUnit::Microsecond);
        else if (unit_str == QLatin1String("ms") || unit_str == QLatin1String("m"))
            t.Set(valu, PlotTimeUnit::Millisecond);
        else if (unit_str == QLatin1String("s"))
            t.Set(valu, PlotTimeUnit::Second);
        else
            t.Set(valu, PlotTimeUnit::Second);
        return true;
    }

private:
    double m_sec = 0.0;
    double m_max = 200.0;
    double m_min = kPlotTimeEpsilon;

    void createSimpleString(QString &s) const
    {
        bool neg = false;
        double sec = m_sec;
        if (sec < 0.0) { neg = true; sec = -sec; }
        const char *sign = neg ? "-" : "";
        if (sec < 1.0e-3)
            s = QString::asprintf("%s%.3f us", sign, sec * 1.0e6);
        else if (sec < 1.0)
            s = QString::asprintf("%s%.3f ms", sign, sec * 1.0e3);
        else
            s = QString::asprintf("%s%.3f s", sign, sec);
    }
};

struct PlotScale {
    double centerHz   = 1.0e9;
    double spanHz     = 20.0e6;
    double refLevel   = 0.0;
    double div        = 10.0;
    PlotAmpUnits ampUnits = PlotAmpUnits::DBM;

    double startHz() const { return centerHz - spanHz * 0.5; }
    double stopHz()  const { return centerHz + spanHz * 0.5; }

    void setStartStop(double start, double stop)
    {
        centerHz = (start + stop) * 0.5;
        spanHz   = std::max(1.0, stop - start);
    }
};

enum class PlotTraceType {
    Off = 0,
    Normal,
    MaxHold,
    MinHold,
    MinAndMax,
    Average
};

static const int kPlotMaxTraces = 5;

struct PlotTraceData {
    std::vector<float> maxValues;
    std::vector<float> minValues;
    double startHz = 0.0;
    double stopHz  = 0.0;
    PlotTraceType type = PlotTraceType::Normal;
    int averageCount = 10;
    bool active = true;

    int length() const { return static_cast<int>(maxValues.size()); }
    bool isEmpty() const { return maxValues.empty(); }
    bool Active() const { return active && !maxValues.empty(); }

    double StartFreq() const { return startHz; }
    double StopFreq()  const { return stopHz; }
    double BinSize() const {
        const int n = length();
        if (n <= 1) return 0.0;
        return (stopHz - startHz) / double(n - 1);
    }

    float *Max() { return maxValues.empty() ? nullptr : maxValues.data(); }
    float *Min() { return minValues.empty() ? nullptr : minValues.data(); }
    const float *Max() const { return maxValues.empty() ? nullptr : maxValues.data(); }
    const float *Min() const { return minValues.empty() ? nullptr : minValues.data(); }

    void clear() {
        maxValues.clear();
        minValues.clear();
        startHz = stopHz = 0.0;
    }

    void setSize(int n)
    {
        maxValues.resize(std::max(0, n), -200.0f);
        minValues.resize(std::max(0, n), -200.0f);
    }

    void setFrom(const float *maxData, const float *minData, int n,
                 double fStart, double fStop)
    {
        if (!maxData || n <= 0) {
            clear();
            return;
        }
        maxValues.assign(maxData, maxData + n);
        if (minData)
            minValues.assign(minData, minData + n);
        else
            minValues.assign(maxData, maxData + n);
        startHz = fStart;
        stopHz  = fStop;
        active  = true;
    }

    void setFromArray(const float *data, int n, double fStart, double fStop)
    {
        setFrom(data, data, n, fStart, fStop);
    }


    double freqAt(int index) const {
        return startHz + double(index) * BinSize();
    }


    int indexOfFreq(double freqHz) const {
        const int n = length();
        if (n <= 0) return 0;
        const double bs = BinSize();
        if (bs <= 0.0) return 0;
        int idx = int(std::lround((freqHz - startHz) / bs));
        if (idx < 0) idx = 0;
        if (idx >= n) idx = n - 1;
        return idx;
    }



    bool getSignalPeak(double *freqHz, double *ampDb,
                       double minAmpDb = -1.0e30) const {
        const int n = length();
        if (n <= 0) {
            if (freqHz) *freqHz = 0.0;
            if (ampDb)  *ampDb  = 0.0;
            return false;
        }
        double best = -1.0e30;
        int bestI = -1;
        for (int i = 0; i < n; ++i) {
            const double v = maxValues[static_cast<size_t>(i)];
            if (v < minAmpDb)
                continue;
            if (v > best) {
                best = v;
                bestI = i;
            }
        }
        if (bestI < 0)
            return false;
        if (freqHz) *freqHz = freqAt(bestI);
        if (ampDb)  *ampDb  = best;
        return true;
    }



    bool getPeakLeft(int fromIndex, double *freqHz, double *ampDb,
                     double minAmpDb = -1.0e30) const {
        const int n = length();
        if (n <= 2 || fromIndex <= 0) return false;
        int i = std::min(fromIndex, n - 1) - 1;
        while (i > 0) {

            while (i > 0 && maxValues[static_cast<size_t>(i)] <= maxValues[static_cast<size_t>(i + 1)])
                --i;
            while (i > 0 && maxValues[static_cast<size_t>(i)] <= maxValues[static_cast<size_t>(i - 1)])
                --i;
            if (i <= 0)
                return false;
            const double v = maxValues[static_cast<size_t>(i)];
            if (v >= minAmpDb) {
                if (freqHz) *freqHz = freqAt(i);
                if (ampDb)  *ampDb  = v;
                return true;
            }

            --i;
        }
        return false;
    }



    bool getPeakRight(int fromIndex, double *freqHz, double *ampDb,
                      double minAmpDb = -1.0e30) const {
        const int n = length();
        if (n <= 2 || fromIndex >= n - 1) return false;
        int i = std::max(fromIndex, 0) + 1;
        while (i < n) {
            while (i < n - 1 && maxValues[static_cast<size_t>(i)] <= maxValues[static_cast<size_t>(i - 1)])
                ++i;
            while (i < n - 1 && maxValues[static_cast<size_t>(i)] <= maxValues[static_cast<size_t>(i + 1)])
                ++i;
            if (i >= n)
                return false;
            const double v = maxValues[static_cast<size_t>(i)];
            if (v >= minAmpDb) {
                if (freqHz) *freqHz = freqAt(i);
                if (ampDb)  *ampDb  = v;
                return true;
            }
            ++i;
        }
        return false;
    }


    void updateFrom(const PlotTraceData &other) {
        if (other.isEmpty()) return;
        if (isEmpty() || length() != other.length()
                || startHz != other.startHz || stopHz != other.stopHz) {
            *this = other;
            return;
        }
        const int n = length();
        switch (type) {
        case PlotTraceType::Off:
            active = false;
            break;
        case PlotTraceType::Normal:
            maxValues = other.maxValues;
            minValues = other.minValues;
            active = true;
            break;
        case PlotTraceType::MaxHold:
            for (int i = 0; i < n; ++i) {
                const float v = other.maxValues[static_cast<size_t>(i)];
                if (v > maxValues[static_cast<size_t>(i)]) {
                    maxValues[static_cast<size_t>(i)] = v;
                    minValues[static_cast<size_t>(i)] = v;
                }
            }
            active = true;
            break;
        case PlotTraceType::MinHold:
            for (int i = 0; i < n; ++i) {
                const float v = other.minValues.empty()
                        ? other.maxValues[static_cast<size_t>(i)]
                        : other.minValues[static_cast<size_t>(i)];
                if (v < minValues[static_cast<size_t>(i)]) {
                    minValues[static_cast<size_t>(i)] = v;
                    maxValues[static_cast<size_t>(i)] = v;
                }
            }
            active = true;
            break;
        case PlotTraceType::MinAndMax:
            for (int i = 0; i < n; ++i) {
                const float mx = other.maxValues[static_cast<size_t>(i)];
                const float mn = other.minValues.empty() ? mx
                        : other.minValues[static_cast<size_t>(i)];
                if (mx > maxValues[static_cast<size_t>(i)])
                    maxValues[static_cast<size_t>(i)] = mx;
                if (mn < minValues[static_cast<size_t>(i)])
                    minValues[static_cast<size_t>(i)] = mn;
            }
            active = true;
            break;
        case PlotTraceType::Average: {
            const float add = 1.0f / float(std::max(2, averageCount));
            const float remove = 1.0f - add;
            for (int i = 0; i < n; ++i) {
                maxValues[static_cast<size_t>(i)] =
                    maxValues[static_cast<size_t>(i)] * remove
                    + other.maxValues[static_cast<size_t>(i)] * add;
                const float omin = other.minValues.empty()
                        ? other.maxValues[static_cast<size_t>(i)]
                        : other.minValues[static_cast<size_t>(i)];
                minValues[static_cast<size_t>(i)] =
                    minValues[static_cast<size_t>(i)] * remove + omin * add;
            }
            active = true;
            break;
        }
        }
    }
};

enum class PlotPrefsKind {
    Shared   = 0,
    Spectrum = 1,
    Waterfall= 2,
    TimePlot = 3
};

inline QString plotPrefsFileName(PlotPrefsKind kind, const QString &instanceId = QString())
{
    QString base;
    switch (kind) {
    case PlotPrefsKind::Spectrum:  base = QStringLiteral("plot_spectrum"); break;
    case PlotPrefsKind::Waterfall: base = QStringLiteral("plot_waterfall"); break;
    case PlotPrefsKind::TimePlot:  base = QStringLiteral("plot_timeplot"); break;
    default:                       base = QStringLiteral("plot_colors"); break;
    }
    if (!instanceId.isEmpty()) {
        QString id = instanceId;
        for (QChar ch : QStringLiteral("\\/:*?\"<>| "))
            id.replace(ch, QLatin1Char('_'));
        base += QLatin1Char('_') + id;
    }
    return base + QStringLiteral(".ini");
}

struct PlotColors {

    QColor background      = QColor(20, 20, 28);
    QColor plotBackground  = QColor(12, 12, 18);
    QColor graticule       = QColor(60, 60, 80);
    QColor trace           = QColor(255, 230, 0);  // Spike yellow
    QColor text            = QColor(220, 220, 230);

    QColor traceColors[5] = {
        QColor(255, 230, 0),  // primary / Spike yellow
        QColor(80, 170, 255),
        QColor(255, 180, 40),
        QColor(220, 100, 220),
        QColor(255, 110, 100)
    };


    QColor rulerThreshold  = QColor(255, 180, 40);
    QColor rulerBandwidth  = QColor(80, 160, 255);
    QColor rulerWidthRange = QColor(180, 100, 255);
    QColor highlight       = QColor(255, 255, 100);


    QColor maxHold         = QColor(255, 80, 80);
    QColor minHold         = QColor(20, 70, 230);

    QColor markerBackground= QColor(22, 28, 40, 235);
    QColor markerText      = QColor(255, 232, 120);
    QColor limitLines      = QColor(255, 60, 60);


    bool enGrid           = true;
    bool enDisplayFill      = true;   // default on; user prefs may override
    bool enLiner          = false;
    bool enThreshold      = false;
    bool enThresholdAuto  = false;
    bool enTracker        = false;
    bool enFlags          = false;
    bool enZones          = false;
    bool enMaxHold        = false;
    bool enMinHold        = false;
    bool enAverage        = false;
    int  averageCount     = 10;


    bool tpShowI          = true;
    bool tpShowQ          = true;
    bool tpGraticuleBorder= true;
    QColor tpColorI       = QColor(220, 40, 40);
    QColor tpColorQ       = QColor(0, 200, 40);
    QColor tpBackground   = QColor(20, 20, 28);
    QColor tpPlotBackground = QColor(12, 12, 18);
    QColor tpGraticule    = QColor(60, 60, 80);
    QColor tpText         = QColor(220, 220, 230);


    QString imageSavePath;


    int    wfHistoryDurationSec = 60;
    int    wfTimeDensityMs      = 100;
    int    wfScrollDirection    = 0;
    int    wfColorMap           = 0;
    int    wfPowerScaleMode     = 0;
    double wfPowerMin           = -120.0;
    double wfPowerMax           = 0.0;
    bool   wfTimeAxis           = false;  // default: hidden
    bool   wfColorBar           = true;
    QColor wfBackground         = QColor(20, 20, 28);
    QColor wfText               = QColor(220, 220, 230);


    QColor markerBorder         = QColor(0, 210, 165);
    QString flagsSavePath;

    static QString settingsDir()
    {
        const QString app = QCoreApplication::applicationDirPath();
        QDir d(app);
        if (!d.exists(QStringLiteral("settings")))
            d.mkpath(QStringLiteral("settings"));
        return d.filePath(QStringLiteral("settings"));
    }

    void LoadDefaults()
    {
        *this = PlotColors();
    }

    void Save(PlotPrefsKind kind, const QString &instanceId = QString()) const
    {
        Save(settingsDir() + QLatin1Char('/') + plotPrefsFileName(kind, instanceId));
    }

    void Save(const QString &fileName = QString()) const
    {
        const QString path = fileName.isEmpty()
                ? (settingsDir() + QStringLiteral("/plot_colors.ini"))
                : fileName;
        QSettings s(path, QSettings::IniFormat);
        auto saveC = [&](const char *key, const QColor &c) {

            s.setValue(QLatin1String(key),
                       QStringLiteral("#%1").arg(uint(c.rgba()), 8, 16, QLatin1Char('0')));
        };
        saveC("background", background);
        saveC("plotBackground", plotBackground);
        saveC("graticule", graticule);
        saveC("trace", traceColors[0]);
        saveC("traceColor0", traceColors[0]);
        saveC("traceColor1", traceColors[1]);
        saveC("traceColor2", traceColors[2]);
        saveC("traceColor3", traceColors[3]);
        saveC("traceColor4", traceColors[4]);
        saveC("text", text);
        saveC("rulerThreshold", rulerThreshold);
        saveC("rulerBandwidth", rulerBandwidth);
        saveC("rulerWidthRange", rulerWidthRange);
        saveC("highlight", highlight);
        saveC("maxHold", maxHold);
        saveC("minHold", minHold);
        saveC("markerBackground", markerBackground);
        saveC("markerText", markerText);
        saveC("markerBorder", markerBorder);
        saveC("limitLines", limitLines);
        s.setValue(QStringLiteral("enGrid"), enGrid);
        s.setValue(QStringLiteral("enDisplayFill"), enDisplayFill);
        s.setValue(QStringLiteral("enLiner"), enLiner);
        s.setValue(QStringLiteral("enThreshold"), enThreshold);
        s.setValue(QStringLiteral("enThresholdAuto"), enThresholdAuto);
        s.setValue(QStringLiteral("enTracker"), enTracker);
        s.setValue(QStringLiteral("enFlags"), enFlags);
        s.setValue(QStringLiteral("enZones"), enZones);
        s.setValue(QStringLiteral("enMaxHold"), enMaxHold);
        s.setValue(QStringLiteral("enMinHold"), enMinHold);
        s.setValue(QStringLiteral("enAverage"), enAverage);
        s.setValue(QStringLiteral("averageCount"), averageCount);
        s.setValue(QStringLiteral("tpShowI"), tpShowI);
        s.setValue(QStringLiteral("tpShowQ"), tpShowQ);
        s.setValue(QStringLiteral("tpGraticuleBorder"), tpGraticuleBorder);
        saveC("tpColorI", tpColorI);
        saveC("tpColorQ", tpColorQ);
        saveC("tpBackground", tpBackground);
        saveC("tpPlotBackground", tpPlotBackground);
        saveC("tpGraticule", tpGraticule);
        saveC("tpText", tpText);
        s.setValue(QStringLiteral("imageSavePath"), imageSavePath);
        s.setValue(QStringLiteral("wfHistoryDurationSec"), wfHistoryDurationSec);
        s.setValue(QStringLiteral("wfTimeDensityMs"), wfTimeDensityMs);
        s.setValue(QStringLiteral("wfScrollDirection"), wfScrollDirection);
        s.setValue(QStringLiteral("wfColorMap"), wfColorMap);
        s.setValue(QStringLiteral("wfPowerScaleMode"), wfPowerScaleMode);
        s.setValue(QStringLiteral("wfPowerMin"), wfPowerMin);
        s.setValue(QStringLiteral("wfPowerMax"), wfPowerMax);
        s.setValue(QStringLiteral("wfTimeAxis"), wfTimeAxis);
        s.setValue(QStringLiteral("wfColorBar"), wfColorBar);
        s.setValue(QStringLiteral("wfBackground"), wfBackground.name());
        s.setValue(QStringLiteral("wfText"), wfText.name());
        s.setValue(QStringLiteral("flagsSavePath"), flagsSavePath);
    }

    void Load(PlotPrefsKind kind, const QString &instanceId = QString())
    {
        const QString primary = settingsDir() + QLatin1Char('/') + plotPrefsFileName(kind, instanceId);
        if (QFileInfo::exists(primary)) {
            Load(primary);
            return;
        }

        const QString legacy = settingsDir() + QStringLiteral("/plot_colors.ini");
        if (QFileInfo::exists(legacy))
            Load(legacy);
    }

    void Load(const QString &fileName = QString())
    {
        const QString path = fileName.isEmpty()
                ? (settingsDir() + QStringLiteral("/plot_colors.ini"))
                : fileName;
        if (!QFileInfo::exists(path))
            return;
        QSettings s(path, QSettings::IniFormat);
        auto loadC = [&](const char *key, QColor &c) {
            if (s.contains(QLatin1String(key)))
                c = QColor(s.value(QLatin1String(key)).toString());
        };
        loadC("background", background);
        loadC("plotBackground", plotBackground);
        loadC("graticule", graticule);
        loadC("trace", trace);
        loadC("traceColor0", traceColors[0]);
        loadC("traceColor1", traceColors[1]);
        loadC("traceColor2", traceColors[2]);
        loadC("traceColor3", traceColors[3]);
        loadC("traceColor4", traceColors[4]);

        if (!traceColors[0].isValid())
            traceColors[0] = trace;
        else
            trace = traceColors[0];
        loadC("text", text);
        loadC("rulerThreshold", rulerThreshold);
        loadC("rulerBandwidth", rulerBandwidth);
        loadC("rulerWidthRange", rulerWidthRange);
        loadC("highlight", highlight);
        loadC("maxHold", maxHold);
        loadC("minHold", minHold);
        loadC("markerBackground", markerBackground);
        loadC("markerText", markerText);
        loadC("markerBorder", markerBorder);
        loadC("limitLines", limitLines);
        enGrid          = s.value(QStringLiteral("enGrid"), enGrid).toBool();
        enDisplayFill     = s.value(QStringLiteral("enDisplayFill"), enDisplayFill).toBool();
        enLiner         = s.value(QStringLiteral("enLiner"), enLiner).toBool();
        enThreshold     = s.value(QStringLiteral("enThreshold"), enThreshold).toBool();
        enThresholdAuto = s.value(QStringLiteral("enThresholdAuto"), enThresholdAuto).toBool();
        enTracker       = s.value(QStringLiteral("enTracker"), enTracker).toBool();
        enFlags         = s.value(QStringLiteral("enFlags"), enFlags).toBool();
        enZones         = s.value(QStringLiteral("enZones"), enZones).toBool();
        enMaxHold       = s.value(QStringLiteral("enMaxHold"), enMaxHold).toBool();
        enMinHold       = s.value(QStringLiteral("enMinHold"), enMinHold).toBool();
        enAverage       = s.value(QStringLiteral("enAverage"), enAverage).toBool();
        averageCount    = s.value(QStringLiteral("averageCount"), averageCount).toInt();
        if (averageCount < 2) averageCount = 2;
        if (averageCount > 1000) averageCount = 1000;
        tpShowI         = s.value(QStringLiteral("tpShowI"), tpShowI).toBool();
        tpShowQ         = s.value(QStringLiteral("tpShowQ"), tpShowQ).toBool();
        loadC("tpColorI", tpColorI);
        loadC("tpColorQ", tpColorQ);
        loadC("tpBackground", tpBackground);
        loadC("tpPlotBackground", tpPlotBackground);
        loadC("tpGraticule", tpGraticule);
        loadC("tpText", tpText);
        tpGraticuleBorder = s.value(QStringLiteral("tpGraticuleBorder"), tpGraticuleBorder).toBool();
        imageSavePath   = s.value(QStringLiteral("imageSavePath"), imageSavePath).toString();
        wfHistoryDurationSec = s.value(QStringLiteral("wfHistoryDurationSec"), wfHistoryDurationSec).toInt();
        wfTimeDensityMs = s.value(QStringLiteral("wfTimeDensityMs"), wfTimeDensityMs).toInt();
        wfScrollDirection = s.value(QStringLiteral("wfScrollDirection"), wfScrollDirection).toInt();
        wfColorMap = s.value(QStringLiteral("wfColorMap"), wfColorMap).toInt();
        wfPowerScaleMode = s.value(QStringLiteral("wfPowerScaleMode"), wfPowerScaleMode).toInt();
        wfPowerMin = s.value(QStringLiteral("wfPowerMin"), wfPowerMin).toDouble();
        wfPowerMax = s.value(QStringLiteral("wfPowerMax"), wfPowerMax).toDouble();
        wfTimeAxis = s.value(QStringLiteral("wfTimeAxis"), wfTimeAxis).toBool();
        wfColorBar = s.value(QStringLiteral("wfColorBar"), wfColorBar).toBool();
        if (s.contains(QStringLiteral("wfBackground")))
            wfBackground = QColor(s.value(QStringLiteral("wfBackground")).toString());
        if (s.contains(QStringLiteral("wfText")))
            wfText = QColor(s.value(QStringLiteral("wfText")).toString());
        flagsSavePath = s.value(QStringLiteral("flagsSavePath"), flagsSavePath).toString();
    }
};

struct PlotComplexF {
    float re = 0.f;
    float im = 0.f;
    PlotComplexF() = default;
    PlotComplexF(float r, float i) : re(r), im(i) {}
    float real() const { return re; }
    float imag() const { return im; }
};

struct PlotIqCapture {
    std::vector<PlotComplexF> iq;
    int    sweepLen   = 0;
    double sampleRate = 0.0;
    double bandwidth  = 0.0;
    double sweepTime  = 0.0;

    bool empty() const { return iq.empty(); }
    void clear() { iq.clear(); sweepLen = 0; }
};

#endif
