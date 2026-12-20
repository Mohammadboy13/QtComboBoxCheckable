#ifndef TIMEFREQPLOT_H
#define TIMEFREQPLOT_H

#include "plot.h"
#include <QElapsedTimer>
#include <QVector>
#include <QFrame>
#include <QToolButton>
#include <QHash>
#include <vector>
#include <mutex>

/**
 * TimeFreqPlot — scrolling Time (X) vs Frequency (Y) scatter plot.
 *
 * Data arrives on the RIGHT; older samples shift LEFT.
 * Each point carries az / el / id and shows a hover tooltip.
 *
 * Time model:
 *  - History buffer (m_historySec): how long samples are retained.
 *  - View span (m_viewSpanSec): width of the visible time window.
 *  - Follow-live: right edge tracks wall clock so the plot keeps moving
 *    even when no new samples arrive.
 *  - Scroll (wheel / middle-drag): pan the view inside the history;
 *    leaves follow-live until "Live" is pressed again.
 *
 * Features (toggle via setCapabilities / individual setters):
 *  - Rectangular display zoom (button + drag)
 *  - Point selection (time-freq rect / time band / freq band)
 *  - Shift-drag or Select tool → pointsSelected(...)
 */
class TimeFreqPlot : public Plot
{
    Q_OBJECT
public:
    /** One detection / event point. */
    struct Sample {
        double  timeSec = 0.0;   // absolute or relative time (seconds)
        double  freqHz  = 0.0;   // frequency
        double  az      = 0.0;   // azimuth (deg)
        double  el      = 0.0;   // elevation (deg)
        QString id;              // track / emitter id
        qint64  birthMs = 0;     // internal arrival clock (ms)
    };

    /** Selection geometry mode. */
    enum class SelectMode {
        TimeFreqRect = 0,  // free rectangle in time × frequency
        TimeBand     = 1,  // full-height vertical band (time range only)
        FreqBand     = 2   // full-width horizontal band (frequency range only)
    };

    struct Capabilities {
        bool styleDialog = true;
        bool grid        = true;
        bool fade        = false;   // optional age fade
        bool zoom        = true;
        bool select      = true;
        bool hoverHint   = true;
    };

    explicit TimeFreqPlot(QWidget *parent = nullptr,
                          const QString &instanceId = QString());
    ~TimeFreqPlot() override;

    // ---- capabilities / toggles ----
    void setCapabilities(const Capabilities &c);
    Capabilities capabilities() const { return caps; }

    void setZoomEnabled(bool on);
    void setSelectEnabled(bool on);
    void setHoverHintEnabled(bool on);
    void setGridEnabled(bool on);
    void setFadeEnabled(bool on);

    void setSelectMode(SelectMode mode);
    SelectMode selectMode() const { return m_selectMode; }

    // ---- data API ----
    /**
     * Append one sample at the RIGHT edge of the plot.
     * Arrival time is always the plot clock ("now"): delayed packets still
     * appear at the live end; older points drift left as time advances.
     * The timeSec argument is ignored (kept for API compatibility).
     */
    void addSample(double freqHz, double az, double el, const QString &id,
                   double timeSec = -1.0);

    /** Same as above: stamps sample with arrival time (now), not in.timeSec. */
    void addSample(const Sample &s);

    /** Batch append; each item is stamped with arrival time (now). */
    void addSamples(const QVector<Sample> &list);

    void clearSamples();

    /** How long to keep samples in memory (seconds). Independent of view span. */
    void setHistoryDurationSec(double sec);
    double historyDurationSec() const { return m_historySec; }

    /** Visible time window width (seconds). Must be ≤ history. */
    void setViewSpanSec(double sec);
    double viewSpanSec() const { return m_viewSpanSec; }

    /** When true, right edge of the view tracks "now" (even with no new data). */
    void setFollowLive(bool on);
    bool isFollowLive() const { return m_followLive; }

    /** Pan the visible window by deltaSec (negative = older / left). Leaves follow-live. */
    void scrollTimeBy(double deltaSec);

    /** Jump view so right edge is at timeSec (clamped into history). Leaves follow-live. */
    void setViewStop(double timeSec);

    void setMaxPoints(int n);
    int  maxPoints() const { return m_maxPoints; }

    void setPointRadiusPx(float r);
    float pointRadiusPx() const { return m_radiusPx; }

    void setPersistenceMs(int ms);   // fade age if caps.fade
    int  persistenceMs() const { return m_persistMs; }

    /** Manual frequency axis when not zoomed. */
    void setFrequencyRange(double minHz, double maxHz);
    double frequencyMin() const { return m_freqMin; }
    double frequencyMax() const { return m_freqMax; }

    /** Auto-fit Y to data (±margin). */
    void setAutoFrequencyRange(bool on);
    bool isAutoFrequencyRange() const { return m_autoFreq; }

    void resetDisplayZoom();

    void loadPrefs();
    void savePrefs() const;

signals:
    void contextMenuRequested(const QPoint &point);

    /** Emitted after a selection rectangle / band is finished. */
    void pointsSelected(const QVector<Sample> &points);

    /** Time and frequency limits of the last selection (even if empty). */
    void rangeSelected(double t0, double t1, double f0, double f1);

    void zoomRectApplied(double t0, double t1, double f0, double f1);
    void zoomCleared();

    void followLiveChanged(bool on);

public slots:
    void openStyleDialog();
    void followLive();   // re-attach view to "now"

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void paint();
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private:
    void layoutGrat();
    void layoutToolButtons();
    void renderGraticule();
    void renderGrid();
    void renderPoints();
    void renderScaleText(QPainter &p);
    void renderSelectionOverlay(QPainter &p);
    void pruneLocked(qint64 nowMs);
    void updateTimeWindowLocked();
    void advanceClockWindow();   // called on live refresh: move view when following

    double nowSec() const;       // wall clock from m_clock (always advances)

    // view (respects display zoom)
    double viewTimeStart() const;
    double viewTimeStop() const;
    double viewFreqMin() const;
    double viewFreqMax() const;

    double timeToNorm(double t) const;
    double freqToNorm(double f) const;

    void applyZoomRect(const QRect &r);
    void zoomBack();
    void clampViewToHistory();

    struct ZoomLevel {
        double t0 = 0, t1 = 0;
        double f0 = 0, f1 = 0;
        bool   baseView = false;
    };

    Capabilities caps;
    mutable std::mutex m_mutex;
    std::vector<Sample> m_samples;
    QElapsedTimer m_clock;

    // selection
    SelectMode m_selectMode = SelectMode::TimeFreqRect;
    bool   m_selToolOn   = false;
    bool   m_selecting   = false;
    QPoint m_selStart;
    QPoint m_selEnd;

    // zoom
    bool   m_zoomToolOn   = false;
    bool   m_zoomDragging = false;
    QPoint m_zoomOrigin;
    QPoint m_zoomCurrent;
    QVector<ZoomLevel> m_zoomStack;

    // time pan (middle button)
    bool   m_panning      = false;
    QPoint m_panOrigin;
    double m_panViewStop0 = 0.0;

    // axes (base, when not zoomed)
    double m_historySec  = 300.0;  // retention buffer
    double m_viewSpanSec = 30.0;   // visible window width
    bool   m_followLive  = true;   // right edge tracks "now"
    double m_timeStart   = 0.0;    // left edge of visible window
    double m_timeStop    = 30.0;   // right edge of visible window
    double m_freqMin     = 0.0;
    double m_freqMax     = 6.0e9;
    bool   m_autoFreq    = true;

    int    m_persistMs  = 0;
    int    m_maxPoints  = 8000;
    float  m_radiusPx   = 5.0f;

    QColor m_pointColor = QColor(80, 190, 255);
    GLFont textFont{10};

    QFrame      *m_toolPanel = nullptr;
    QToolButton *m_zoomBtn   = nullptr;
    QToolButton *m_unzoomBtn = nullptr;
    QToolButton *m_selBtn    = nullptr;
    QToolButton *m_modeBtn   = nullptr; // cycles select mode
    QToolButton *m_liveBtn   = nullptr; // re-follow "now"
};

#endif // TIMEFREQPLOT_H
