#include "timefreqplot.h"

#include <QPainter>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QContextMenuEvent>
#include <QShowEvent>
#include <QResizeEvent>
#include <QMenu>
#include <QDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolTip>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QSettings>
#include <QTimer>
#include <QPixmap>
#include <QIcon>
#include <cmath>
#include <algorithm>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ---------------------------------------------------------------------------
TimeFreqPlot::TimeFreqPlot(QWidget *parent, const QString &instanceId)
    : Plot(parent)
{
    if (!instanceId.isEmpty())
        setPrefsInstanceId(instanceId);
    setPrefsKind(PlotPrefsKind::Shared);
    m_clock.start();
    setMouseTracking(true);
    setScale(1.0e9, 20.0e6, 0.0, 10.0);
    m_colors.background = QColor(22, 26, 36);
    m_colors.text       = QColor(220, 224, 232);
    m_colors.graticule  = QColor(90, 100, 120);

    // Seed view to [0, viewSpan] until clock advances
    m_timeStop  = m_viewSpanSec;
    m_timeStart = 0.0;

    ensureLiveRefresh();
    setLiveRefresh(true, 33);

    // Advance time window every live-refresh tick (even with no new samples)
    if (m_liveRefreshTimer) {
        QObject::connect(m_liveRefreshTimer, &QTimer::timeout, this, [this]() {
            advanceClockWindow();
        });
    }

    // tool panel (top-right)
    m_toolPanel = new QFrame(this);
    m_toolPanel->setObjectName(QStringLiteral("tfToolPanel"));
    m_toolPanel->setStyleSheet(
        "QFrame#tfToolPanel {"
        "  background-color: rgba(30,30,30,210);"
        "  border: 1px solid rgba(255,255,255,40);"
        "  border-radius: 4px;"
        "}"
        "QToolButton { background: transparent; border: none; padding: 2px; }"
        "QToolButton:hover { background: rgba(255,255,255,40); border-radius: 3px; }"
        "QToolButton:checked { background: rgba(0,140,255,160); border-radius: 3px; }"
    );
    auto *lay = new QHBoxLayout(m_toolPanel);
    lay->setContentsMargins(4, 2, 4, 2);
    lay->setSpacing(2);

    // Select tool
    m_selBtn = new QToolButton(m_toolPanel);
    m_selBtn->setCheckable(true);
    m_selBtn->setAutoRaise(true);
    m_selBtn->setFixedSize(26, 22);
    m_selBtn->setToolTip(tr("Select points (draw range)"));
    {
        QPixmap pm(18, 18);
        pm.fill(Qt::transparent);
        QPainter ip(&pm);
        ip.setPen(QPen(QColor(240, 240, 240), 1.6));
        ip.setBrush(Qt::NoBrush);
        ip.drawRect(QRectF(3, 3, 12, 12));
        ip.end();
        m_selBtn->setIcon(QIcon(pm));
        m_selBtn->setIconSize(QSize(16, 16));
    }
    connect(m_selBtn, &QToolButton::toggled, this, [this](bool on) {
        m_selToolOn = on && caps.select;
        if (on && m_zoomBtn)
            m_zoomBtn->setChecked(false);
        if (!on) {
            m_selecting = false;
            unsetCursor();
        }
        scheduleUpdate();
    });
    lay->addWidget(m_selBtn);

    // Select mode cycle (T×F / Time / Freq)
    m_modeBtn = new QToolButton(m_toolPanel);
    m_modeBtn->setAutoRaise(true);
    m_modeBtn->setFixedSize(34, 22);
    m_modeBtn->setText(QStringLiteral("T×F"));
    m_modeBtn->setToolTip(tr("Selection mode: Time×Freq / Time band / Freq band"));
    connect(m_modeBtn, &QToolButton::clicked, this, [this]() {
        const int next = (int(m_selectMode) + 1) % 3;
        setSelectMode(SelectMode(next));
    });
    lay->addWidget(m_modeBtn);

    // Zoom tool
    m_zoomBtn = new QToolButton(m_toolPanel);
    m_zoomBtn->setCheckable(true);
    m_zoomBtn->setAutoRaise(true);
    m_zoomBtn->setFixedSize(26, 22);
    m_zoomBtn->setToolTip(tr("Rectangular Zoom"));
    {
        QPixmap pm(20, 20);
        pm.fill(Qt::transparent);
        QPainter ip(&pm);
        ip.setRenderHint(QPainter::Antialiasing, true);
        ip.setPen(QPen(QColor(240, 240, 240), 1.8));
        ip.setBrush(Qt::NoBrush);
        ip.drawEllipse(QRectF(2.5, 2.5, 10, 10));
        ip.drawLine(QPointF(11.5, 11.5), QPointF(17, 17));
        ip.end();
        m_zoomBtn->setIcon(QIcon(pm));
        m_zoomBtn->setIconSize(QSize(18, 18));
    }
    connect(m_zoomBtn, &QToolButton::toggled, this, [this](bool on) {
        m_zoomToolOn = on && caps.zoom;
        if (on && m_selBtn)
            m_selBtn->setChecked(false);
        if (!on) {
            m_zoomDragging = false;
            unsetCursor();
        } else {
            setCursor(Qt::CrossCursor);
        }
        scheduleUpdate();
    });
    lay->addWidget(m_zoomBtn);

    // Unzoom
    m_unzoomBtn = new QToolButton(m_toolPanel);
    m_unzoomBtn->setAutoRaise(true);
    m_unzoomBtn->setFixedSize(26, 22);
    m_unzoomBtn->setToolTip(tr("Exit zoom (full view)"));
    {
        QPixmap pm(20, 20);
        pm.fill(Qt::transparent);
        QPainter ip(&pm);
        ip.setRenderHint(QPainter::Antialiasing, true);
        ip.setPen(QPen(QColor(240, 240, 240), 1.8));
        ip.drawRect(QRectF(3, 3, 12, 12));
        ip.drawLine(QPointF(6, 9), QPointF(12, 9));
        ip.end();
        m_unzoomBtn->setIcon(QIcon(pm));
        m_unzoomBtn->setIconSize(QSize(18, 18));
    }
    connect(m_unzoomBtn, &QToolButton::clicked, this, [this]() {
        resetDisplayZoom();
        if (m_zoomBtn)
            m_zoomBtn->setChecked(false);
    });
    lay->addWidget(m_unzoomBtn);

    // Live / follow-now
    m_liveBtn = new QToolButton(m_toolPanel);
    m_liveBtn->setCheckable(true);
    m_liveBtn->setChecked(true);
    m_liveBtn->setAutoRaise(true);
    m_liveBtn->setFixedSize(34, 22);
    m_liveBtn->setText(QStringLiteral("Live"));
    m_liveBtn->setToolTip(tr("Follow live time (right edge = now).\n"
                             "Wheel or middle-drag pans history and turns Live off."));
    connect(m_liveBtn, &QToolButton::toggled, this, [this](bool on) {
        setFollowLive(on);
    });
    lay->addWidget(m_liveBtn);

    m_toolPanel->adjustSize();
    QTimer::singleShot(0, this, [this]() { layoutToolButtons(); });
}

TimeFreqPlot::~TimeFreqPlot() = default;

// ---------------------------------------------------------------------------
void TimeFreqPlot::setCapabilities(const Capabilities &c)
{
    caps = c;
    if (m_zoomBtn)   m_zoomBtn->setVisible(caps.zoom);
    if (m_unzoomBtn)  m_unzoomBtn->setVisible(caps.zoom);
    if (m_selBtn)    m_selBtn->setVisible(caps.select);
    if (m_modeBtn)   m_modeBtn->setVisible(caps.select);
    if (!caps.zoom) {
        m_zoomToolOn = false;
        if (m_zoomBtn) m_zoomBtn->setChecked(false);
    }
    if (!caps.select) {
        m_selToolOn = false;
        if (m_selBtn) m_selBtn->setChecked(false);
    }
    scheduleUpdate();
}

void TimeFreqPlot::setZoomEnabled(bool on)
{
    Capabilities c = caps;
    c.zoom = on;
    setCapabilities(c);
}

void TimeFreqPlot::setSelectEnabled(bool on)
{
    Capabilities c = caps;
    c.select = on;
    setCapabilities(c);
}

void TimeFreqPlot::setHoverHintEnabled(bool on)
{
    Capabilities c = caps;
    c.hoverHint = on;
    setCapabilities(c);
}

void TimeFreqPlot::setGridEnabled(bool on)
{
    Capabilities c = caps;
    c.grid = on;
    setCapabilities(c);
}

void TimeFreqPlot::setFadeEnabled(bool on)
{
    Capabilities c = caps;
    c.fade = on;
    setCapabilities(c);
}

void TimeFreqPlot::setSelectMode(SelectMode mode)
{
    m_selectMode = mode;
    if (m_modeBtn) {
        switch (mode) {
        case SelectMode::TimeFreqRect: m_modeBtn->setText(QStringLiteral("T×F")); break;
        case SelectMode::TimeBand:     m_modeBtn->setText(QStringLiteral("Time")); break;
        case SelectMode::FreqBand:     m_modeBtn->setText(QStringLiteral("Freq")); break;
        }
    }
    scheduleUpdate();
}

// ---------------------------------------------------------------------------
double TimeFreqPlot::nowSec() const
{
    return double(m_clock.elapsed()) * 0.001;
}

void TimeFreqPlot::addSample(double freqHz, double az, double el,
                             const QString &id, double /*timeSec*/)
{
    // Always stamp with arrival time so delayed data still lands on the live
    // (right) edge; existing points drift left as the clock advances.
    Sample s;
    s.freqHz  = freqHz;
    s.az      = az;
    s.el      = el;
    s.id      = id;
    s.birthMs = m_clock.elapsed();
    s.timeSec = double(s.birthMs) * 0.001; // == nowSec()
    addSample(s);
}

void TimeFreqPlot::addSample(const Sample &in)
{
    Sample s = in;
    // Force present time at entry (ignore caller's delayed timestamp).
    s.birthMs = m_clock.elapsed();
    s.timeSec = double(s.birthMs) * 0.001;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_samples.push_back(s);
        if (int(m_samples.size()) > m_maxPoints)
            m_samples.erase(m_samples.begin(),
                            m_samples.begin() + (int(m_samples.size()) - m_maxPoints));
        updateTimeWindowLocked();
        pruneLocked(s.birthMs);
    }
    // Stay glued to live edge when new data arrives
    if (!displayZoomActive())
        setFollowLive(true);
    scheduleUpdate();
}

void TimeFreqPlot::addSamples(const QVector<Sample> &list)
{
    if (list.isEmpty())
        return;
    const qint64 nowMs = m_clock.elapsed();
    const double tNow  = double(nowMs) * 0.001;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_samples.reserve(m_samples.size() + size_t(list.size()));
        for (const Sample &in : list) {
            Sample s = in;
            // All items in this batch share arrival time (present).
            s.birthMs = nowMs;
            s.timeSec = tNow;
            m_samples.push_back(s);
        }
        if (int(m_samples.size()) > m_maxPoints)
            m_samples.erase(m_samples.begin(),
                            m_samples.begin() + (int(m_samples.size()) - m_maxPoints));
        updateTimeWindowLocked();
        pruneLocked(nowMs);
    }
    if (!displayZoomActive())
        setFollowLive(true);
    scheduleUpdate();
}

void TimeFreqPlot::clearSamples()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_samples.clear();
    scheduleUpdate();
}

void TimeFreqPlot::setHistoryDurationSec(double sec)
{
    m_historySec = qBound(0.5, sec, 86400.0);
    if (m_viewSpanSec > m_historySec)
        m_viewSpanSec = m_historySec;
    std::lock_guard<std::mutex> lock(m_mutex);
    updateTimeWindowLocked();
    pruneLocked(m_clock.elapsed());
    scheduleUpdate();
}

void TimeFreqPlot::setViewSpanSec(double sec)
{
    m_viewSpanSec = qBound(0.1, sec, m_historySec);
    if (m_followLive) {
        const double n = nowSec();
        m_timeStop  = n;
        m_timeStart = n - m_viewSpanSec;
    } else {
        // keep right edge, adjust left
        m_timeStart = m_timeStop - m_viewSpanSec;
        clampViewToHistory();
    }
    scheduleUpdate();
}

void TimeFreqPlot::setFollowLive(bool on)
{
    if (m_followLive == on)
        return;
    m_followLive = on;
    if (m_liveBtn && m_liveBtn->isChecked() != on) {
        QSignalBlocker b(m_liveBtn);
        m_liveBtn->setChecked(on);
    }
    if (on) {
        // clear rectangular zoom so base follow window is visible
        clearDisplayZoom();
        m_zoomStack.clear();
        const double n = nowSec();
        m_timeStop  = n;
        m_timeStart = n - m_viewSpanSec;
    }
    emit followLiveChanged(on);
    scheduleUpdate();
}

void TimeFreqPlot::followLive()
{
    setFollowLive(true);
}

void TimeFreqPlot::scrollTimeBy(double deltaSec)
{
    if (displayZoomActive())
        return; // rect-zoom owns the window; unzoom first
    setFollowLive(false);
    m_timeStop  += deltaSec;
    m_timeStart  = m_timeStop - m_viewSpanSec;
    clampViewToHistory();
    scheduleUpdate();
}

void TimeFreqPlot::setViewStop(double timeSec)
{
    if (displayZoomActive())
        return;
    setFollowLive(false);
    m_timeStop  = timeSec;
    m_timeStart = m_timeStop - m_viewSpanSec;
    clampViewToHistory();
    scheduleUpdate();
}

void TimeFreqPlot::clampViewToHistory()
{
    const double n = nowSec();
    const double histStart = n - m_historySec;
    // right edge cannot go past "now"
    if (m_timeStop > n) {
        m_timeStop  = n;
        m_timeStart = m_timeStop - m_viewSpanSec;
    }
    // left edge cannot go before history start
    if (m_timeStart < histStart) {
        m_timeStart = histStart;
        m_timeStop  = m_timeStart + m_viewSpanSec;
        if (m_timeStop > n) {
            m_timeStop  = n;
            m_timeStart = m_timeStop - m_viewSpanSec;
        }
    }
}

void TimeFreqPlot::setMaxPoints(int n)
{
    m_maxPoints = qBound(50, n, 500000);
    std::lock_guard<std::mutex> lock(m_mutex);
    if (int(m_samples.size()) > m_maxPoints)
        m_samples.erase(m_samples.begin(),
                        m_samples.begin() + (int(m_samples.size()) - m_maxPoints));
    scheduleUpdate();
}

void TimeFreqPlot::setPointRadiusPx(float r)
{
    m_radiusPx = qBound(1.5f, r, 16.0f);
    scheduleUpdate();
}

void TimeFreqPlot::setPersistenceMs(int ms)
{
    m_persistMs = qBound(0, ms, 120000);
    scheduleUpdate();
}

void TimeFreqPlot::setFrequencyRange(double minHz, double maxHz)
{
    if (!(maxHz > minHz))
        return;
    m_freqMin = minHz;
    m_freqMax = maxHz;
    m_autoFreq = false;
    scheduleUpdate();
}

void TimeFreqPlot::setAutoFrequencyRange(bool on)
{
    m_autoFreq = on;
    scheduleUpdate();
}

void TimeFreqPlot::advanceClockWindow()
{
    // Keep view tracking wall clock when follow-live is on (no data required).
    // Also prune history periodically.
    const double n = nowSec();
    bool changed = false;

    if (m_followLive && !displayZoomActive()) {
        m_timeStop  = n;
        m_timeStart = n - m_viewSpanSec;
        changed = true;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        // auto-freq from data still in buffer
        if (m_autoFreq && !m_samples.empty()) {
            double fMin = m_samples.front().freqHz;
            double fMax = fMin;
            for (const Sample &s : m_samples) {
                fMin = std::min(fMin, s.freqHz);
                fMax = std::max(fMax, s.freqHz);
            }
            const double pad = std::max(1.0, (fMax - fMin) * 0.05);
            const double nf0 = fMin - pad;
            const double nf1 = (fMax + pad <= nf0) ? nf0 + 1.0e6 : fMax + pad;
            if (std::fabs(nf0 - m_freqMin) > 1e-6 || std::fabs(nf1 - m_freqMax) > 1e-6) {
                m_freqMin = nf0;
                m_freqMax = nf1;
                changed = true;
            }
        }
        pruneLocked(m_clock.elapsed());
    }

    if (changed)
        scheduleUpdate();
}

void TimeFreqPlot::updateTimeWindowLocked()
{
    // Frequency auto-range only; time window is driven by clock / scroll.
    if (m_autoFreq && !m_samples.empty()) {
        double fMin = m_samples.front().freqHz;
        double fMax = fMin;
        for (const Sample &s : m_samples) {
            fMin = std::min(fMin, s.freqHz);
            fMax = std::max(fMax, s.freqHz);
        }
        const double pad = std::max(1.0, (fMax - fMin) * 0.05);
        m_freqMin = fMin - pad;
        m_freqMax = fMax + pad;
        if (m_freqMax <= m_freqMin)
            m_freqMax = m_freqMin + 1.0e6;
    }

    if (m_followLive && !displayZoomActive()) {
        const double n = nowSec();
        m_timeStop  = n;
        m_timeStart = n - m_viewSpanSec;
    }
}

void TimeFreqPlot::pruneLocked(qint64 nowMs)
{
    // drop by history buffer relative to wall clock "now"
    const double cutoff = nowSec() - m_historySec;
    size_t keep = 0;
    while (keep < m_samples.size() && m_samples[keep].timeSec < cutoff)
        ++keep;
    if (keep > 0)
        m_samples.erase(m_samples.begin(), m_samples.begin() + int(keep));

    if (caps.fade && m_persistMs > 0) {
        keep = 0;
        while (keep < m_samples.size()
               && nowMs - m_samples[keep].birthMs > m_persistMs)
            ++keep;
        if (keep > 0)
            m_samples.erase(m_samples.begin(), m_samples.begin() + int(keep));
    }
}

// ---------------------------------------------------------------------------
double TimeFreqPlot::viewTimeStart() const
{
    return displayZoomActive() ? displayZoomStart() : m_timeStart;
}

double TimeFreqPlot::viewTimeStop() const
{
    return displayZoomActive() ? displayZoomStop() : m_timeStop;
}

double TimeFreqPlot::viewFreqMin() const
{
    // map phase-style: ref = top (freq max), div*10 = full span
    return displayZoomActive()
            ? (displayZoomRef() - displayZoomDiv() * 10.0)
            : m_freqMin;
}

double TimeFreqPlot::viewFreqMax() const
{
    return displayZoomActive() ? displayZoomRef() : m_freqMax;
}

double TimeFreqPlot::timeToNorm(double t) const
{
    const double a = viewTimeStart();
    const double b = viewTimeStop();
    const double span = b - a;
    if (span < 1e-15)
        return 0.0;
    return (t - a) / span;
}

double TimeFreqPlot::freqToNorm(double f) const
{
    const double a = viewFreqMin();
    const double b = viewFreqMax();
    const double span = b - a;
    if (span < 1e-15)
        return 0.0;
    return (f - a) / span;
}

// ---------------------------------------------------------------------------
void TimeFreqPlot::initializeGL()
{
    Plot::initializeGL();
}

void TimeFreqPlot::resizeGL(int, int)
{
    layoutGrat();
    layoutToolButtons();
}

void TimeFreqPlot::showEvent(QShowEvent *e)
{
    onPlotShown();
    QOpenGLWidget::showEvent(e);
    layoutToolButtons();
}

void TimeFreqPlot::resizeEvent(QResizeEvent *e)
{
    QOpenGLWidget::resizeEvent(e);
    layoutToolButtons();
}

void TimeFreqPlot::layoutGrat()
{
    if (width() >= 600) textFont = GLFont(11);
    else if (width() <= 350) textFont = GLFont(9);
    else textFont = GLFont(10);

    const int textHeight = textFont.getTextHeight() + 2;
    const int leftPad  = textFont.getTextWidth(QStringLiteral("9999.9 MHz")) + 12;
    const int rightPad = 12;
    grat_ll.setX(leftPad);
    grat_ll.setY(textHeight * 2);
    grat_ul.setY(height() - textHeight * 2);
    grat_sz.setX(qMax(20, width() - leftPad - rightPad));
    grat_sz.setY(qMax(20, height() - textHeight * 4));
    grat_ul.setX(grat_ll.x());
}

void TimeFreqPlot::layoutToolButtons()
{
    if (!m_toolPanel) return;
    m_toolPanel->adjustSize();
    const int x = width() - m_toolPanel->width() - 8;
    m_toolPanel->move(qMax(4, x), 6);
    m_toolPanel->raise();
}

void TimeFreqPlot::paintGL()
{
    paint();
}

void TimeFreqPlot::paint()
{
    if (!isValid())
        return;

    layoutGrat();
    if (width() < 80 || grat_sz.y() <= 0)
        return;

    // Ensure follow-live window is current for this frame
    if (m_followLive && !displayZoomActive()) {
        const double n = nowSec();
        m_timeStop  = n;
        m_timeStart = n - m_viewSpanSec;
    }

    glClearColor(m_colors.background.redF(),
                 m_colors.background.greenF(),
                 m_colors.background.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    setupOrthoProjection(width(), height());
    glViewport(0, 0, width(), height());

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POINT_SMOOTH);
    glHint(GL_POINT_SMOOTH_HINT, GL_NICEST);
    glEnable(GL_LINE_SMOOTH);
    glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);

    renderGraticule();
    if (caps.grid)
        renderGrid();
    renderPoints();

    resetGLStateBeforePainter();
    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    renderScaleText(p);
    renderSelectionOverlay(p);
    p.end();
}

void TimeFreqPlot::renderGraticule()
{
    QColor border = m_colors.graticule.isValid() ? m_colors.graticule
                                                 : QColor(90, 100, 120);
    glColor4f(border.redF(), border.greenF(), border.blueF(), 0.95f);
    glLineWidth(1.5f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(float(grat_ll.x()), float(grat_ll.y()));
    glVertex2f(float(grat_ll.x() + grat_sz.x()), float(grat_ll.y()));
    glVertex2f(float(grat_ll.x() + grat_sz.x()), float(grat_ll.y() + grat_sz.y()));
    glVertex2f(float(grat_ll.x()), float(grat_ll.y() + grat_sz.y()));
    glEnd();
}

void TimeFreqPlot::renderGrid()
{
    QColor gc = m_colors.graticule.isValid() ? m_colors.graticule
                                             : QColor(90, 100, 120);
    glColor4f(gc.redF(), gc.greenF(), gc.blueF(), 0.35f);
    glLineWidth(1.0f);
    glBegin(GL_LINES);
    for (int i = 1; i < 10; ++i) {
        const float x = float(grat_ll.x()) + float(i) * float(grat_sz.x()) / 10.0f;
        glVertex2f(x, float(grat_ll.y()));
        glVertex2f(x, float(grat_ll.y() + grat_sz.y()));
    }
    for (int i = 1; i < 8; ++i) {
        const float y = float(grat_ll.y()) + float(i) * float(grat_sz.y()) / 8.0f;
        glVertex2f(float(grat_ll.x()), y);
        glVertex2f(float(grat_ll.x() + grat_sz.x()), y);
    }
    glEnd();
}

void TimeFreqPlot::renderPoints()
{
    const qint64 now = m_clock.elapsed();
    const double t0 = viewTimeStart();
    const double t1 = viewTimeStop();
    const double f0 = viewFreqMin();
    const double f1 = viewFreqMax();
    const double tSpan = qMax(1e-12, t1 - t0);
    const double fSpan = qMax(1e-12, f1 - f0);
    const double gx0 = double(grat_ll.x());
    const double gy0 = double(grat_ll.y());
    const double gw  = double(grat_sz.x());
    const double gh  = double(grat_sz.y());

    glPointSize(m_radiusPx * 2.0f);
    glBegin(GL_POINTS);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        pruneLocked(now);
        for (const Sample &s : m_samples) {
            const double xn = (s.timeSec - t0) / tSpan;
            const double yn = (s.freqHz  - f0) / fSpan;
            if (xn < -0.02 || xn > 1.02 || yn < -0.02 || yn > 1.02)
                continue;

            float alpha = 1.0f;
            if (caps.fade && m_persistMs > 0) {
                const double age = double(now - s.birthMs);
                alpha = float(1.0 - age / double(m_persistMs));
                if (alpha < 0.08f)
                    continue;
                alpha = 0.25f + 0.75f * alpha;
            }

            glColor4f(m_pointColor.redF(), m_pointColor.greenF(),
                      m_pointColor.blueF(), alpha);
            glVertex2f(float(gx0 + xn * gw), float(gy0 + yn * gh));
        }
    }
    glEnd();
}

void TimeFreqPlot::renderScaleText(QPainter &p)
{
    QFont font = textFont.font();
    p.setFont(font);
    QFontMetrics fm(font);
    QColor tc = m_colors.text.isValid() ? m_colors.text : QColor(220, 224, 232);
    p.setPen(tc);

    const double t0 = viewTimeStart();
    const double t1 = viewTimeStop();
    const double f0 = viewFreqMin();
    const double f1 = viewFreqMax();

    auto fmtHz = [](double hz) -> QString {
        const double a = std::fabs(hz);
        if (a >= 1e9) return QString::number(hz / 1e9, 'f', 3) + QStringLiteral(" GHz");
        if (a >= 1e6) return QString::number(hz / 1e6, 'f', 3) + QStringLiteral(" MHz");
        if (a >= 1e3) return QString::number(hz / 1e3, 'f', 2) + QStringLiteral(" kHz");
        return QString::number(hz, 'f', 1) + QStringLiteral(" Hz");
    };
    auto fmtT = [](double sec) -> QString {
        const double a = std::fabs(sec);
        if (a < 1e-3) return QString::number(sec * 1e6, 'f', 1) + QStringLiteral(" us");
        if (a < 1.0)  return QString::number(sec * 1e3, 'f', 2) + QStringLiteral(" ms");
        if (a < 60.0) return QString::number(sec, 'f', 2) + QStringLiteral(" s");
        return QString::number(sec / 60.0, 'f', 2) + QStringLiteral(" min");
    };

    const int topY = 4;
    p.drawText(grat_ll.x(), topY + fm.ascent(),
               QStringLiteral("Freq  %1 … %2").arg(fmtHz(f0), fmtHz(f1)));
    p.drawText(grat_ll.x() + grat_sz.x() / 2 - 40, topY + fm.ascent(),
               QStringLiteral("View %1").arg(fmtT(t1 - t0)));

    // frequency labels (left)
    for (int i = 0; i <= 8; ++i) {
        const double f = f0 + (f1 - f0) * (double(i) / 8.0);
        const int gy = grat_ll.y() + int(std::lround(freqToNorm(f) * grat_sz.y()));
        const int py = height() - gy;
        const QString s = fmtHz(f);
        const int tw = plotTextWidth(fm, s);
        p.drawText(grat_ll.x() - tw - 6, py + fm.ascent() / 2 - 2, s);
    }

    // time labels (bottom) — left = older, right = newer
    const int botY = height() - fm.height() - 2;
    for (int i = 0; i <= 5; ++i) {
        const double t = t0 + (t1 - t0) * (double(i) / 5.0);
        const int gx = grat_ll.x()
                       + int(std::lround(timeToNorm(t) * grat_sz.x()));
        const QString s = fmtT(t);
        const int tw = plotTextWidth(fm, s);
        p.drawText(gx - tw / 2, botY + fm.ascent(), s);
    }

    int nPts = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        nPts = int(m_samples.size());
    }
    QString status = QStringLiteral("Pts %1  |  Hist %2 s  |  View %3 s")
                         .arg(nPts)
                         .arg(m_historySec, 0, 'f', 1)
                         .arg(m_viewSpanSec, 0, 'f', 1);
    if (m_followLive)
        status += QStringLiteral("  |  LIVE");
    else
        status += QStringLiteral("  |  PAUSED");
    if (displayZoomActive() || !m_zoomStack.isEmpty())
        status += QStringLiteral("  |  Zoom x%1")
                      .arg(m_zoomStack.size() + (displayZoomActive() ? 1 : 0));
    p.drawText(grat_ll.x(), height() - grat_ul.y() + fm.ascent() + 2, status);
}

void TimeFreqPlot::renderSelectionOverlay(QPainter &p)
{
    if (m_zoomDragging) {
        QRect r = QRect(m_zoomOrigin, m_zoomCurrent).normalized();
        p.setPen(QPen(QColor(0, 200, 120), 1.5, Qt::DashLine));
        p.setBrush(QColor(0, 200, 120, 40));
        p.drawRect(r);
    }
    if (m_selecting) {
        QRect r = QRect(m_selStart, m_selEnd).normalized();
        // expand to band according to mode
        const int gx = grat_ll.x();
        const int gy = height() - (grat_ll.y() + grat_sz.y());
        const int gw = grat_sz.x();
        const int gh = grat_sz.y();
        if (m_selectMode == SelectMode::TimeBand) {
            r.setTop(gy);
            r.setBottom(gy + gh);
        } else if (m_selectMode == SelectMode::FreqBand) {
            r.setLeft(gx);
            r.setRight(gx + gw);
        }
        p.setPen(QPen(QColor(80, 190, 255), 1, Qt::DashLine));
        p.setBrush(QColor(80, 190, 255, 40));
        p.drawRect(r);
    }
}

// ---------------------------------------------------------------------------
void TimeFreqPlot::applyZoomRect(const QRect &input)
{
    if (!caps.zoom)
        return;

    QRect r = input.normalized();
    const int left   = grat_ll.x();
    const int right  = grat_ll.x() + grat_sz.x();
    const int top    = height() - (grat_ll.y() + grat_sz.y());
    const int bottom = height() - grat_ll.y();
    r.setLeft  (qBound(left,   r.left(),   right));
    r.setRight (qBound(left,   r.right(),  right));
    r.setTop   (qBound(top,    r.top(),    bottom));
    r.setBottom(qBound(top,    r.bottom(), bottom));
    if (r.width() < 6 || r.height() < 6 || grat_sz.x() <= 0 || grat_sz.y() <= 0)
        return;

    const double oldT0 = viewTimeStart();
    const double oldT1 = viewTimeStop();
    const double oldF0 = viewFreqMin();
    const double oldF1 = viewFreqMax();

    const double newT0 = oldT0 + double(r.left()  - left) / grat_sz.x() * (oldT1 - oldT0);
    const double newT1 = oldT0 + double(r.right() - left) / grat_sz.x() * (oldT1 - oldT0);
    const double newF1 = oldF1 - double(r.top()    - top) / grat_sz.y() * (oldF1 - oldF0);
    const double newF0 = oldF1 - double(r.bottom() - top) / grat_sz.y() * (oldF1 - oldF0);
    if (newT1 <= newT0 || newF1 <= newF0)
        return;

    // Leaving live follow while in rect-zoom
    setFollowLive(false);

    ZoomLevel previous;
    previous.t0 = oldT0;
    previous.t1 = oldT1;
    previous.f0 = oldF0;
    previous.f1 = oldF1;
    previous.baseView = !displayZoomActive();
    if (m_zoomStack.size() >= 32)
        m_zoomStack.removeFirst();
    m_zoomStack.push_back(previous);

    // reuse Plot display-zoom: start/stop = time, ref = freqMax, div = span/10
    setDisplayZoom(true, newT0, newT1, newF1, (newF1 - newF0) / 10.0);
    emit zoomRectApplied(newT0, newT1, newF0, newF1);
    scheduleUpdate();
}

void TimeFreqPlot::zoomBack()
{
    if (m_zoomStack.isEmpty()) {
        clearDisplayZoom();
        emit zoomCleared();
    } else {
        const ZoomLevel previous = m_zoomStack.takeLast();
        if (previous.baseView) {
            clearDisplayZoom();
            // restore base view window from stack edges
            m_timeStart = previous.t0;
            m_timeStop  = previous.t1;
            m_viewSpanSec = qMax(0.1, previous.t1 - previous.t0);
            emit zoomCleared();
        } else {
            setDisplayZoom(true, previous.t0, previous.t1,
                           previous.f1, (previous.f1 - previous.f0) / 10.0);
        }
    }
    scheduleUpdate();
}

void TimeFreqPlot::resetDisplayZoom()
{
    m_zoomStack.clear();
    clearDisplayZoom();
    m_zoomDragging = false;
    // return to live follow
    setFollowLive(true);
    emit zoomCleared();
    scheduleUpdate();
}

// ---------------------------------------------------------------------------
void TimeFreqPlot::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::MiddleButton) {
        // time pan
        if (!displayZoomActive()) {
            m_panning = true;
            m_panOrigin = e->pos();
            m_panViewStop0 = m_timeStop;
            setFollowLive(false);
            setCursor(Qt::ClosedHandCursor);
            e->accept();
            return;
        }
    }

    if (e->button() == Qt::RightButton) {
        if (displayZoomActive() || !m_zoomStack.isEmpty()) {
            zoomBack();
        } else {
            emit contextMenuRequested(e->pos());
        }
        e->accept();
        return;
    }

    if (e->button() == Qt::LeftButton) {
        layoutGrat();
        const QRect plotRect(grat_ll.x(),
                             height() - (grat_ll.y() + grat_sz.y()),
                             grat_sz.x(), grat_sz.y());
        if (plotRect.contains(e->pos())) {
            QToolTip::hideText();
            if (m_zoomToolOn) {
                m_zoomDragging = true;
                m_zoomOrigin = m_zoomCurrent = e->pos();
                setCursor(Qt::CrossCursor);
                scheduleUpdate();
                e->accept();
                return;
            }
            if (m_selToolOn || (e->modifiers() & Qt::ShiftModifier)) {
                m_selecting = true;
                m_selStart = m_selEnd = e->pos();
                setCursor(Qt::CrossCursor);
                scheduleUpdate();
                e->accept();
                return;
            }
        }
    }
    Plot::mousePressEvent(e);
}

void TimeFreqPlot::mouseMoveEvent(QMouseEvent *e)
{
    if (m_panning) {
        layoutGrat();
        const double tSpan = qMax(1e-12, m_viewSpanSec);
        const double dx = double(e->pos().x() - m_panOrigin.x());
        // drag right → look at older time (stop decreases)
        const double dSec = -dx / double(qMax(1, grat_sz.x())) * tSpan;
        m_timeStop  = m_panViewStop0 + dSec;
        m_timeStart = m_timeStop - m_viewSpanSec;
        clampViewToHistory();
        scheduleUpdate();
        e->accept();
        return;
    }

    if (m_zoomDragging) {
        m_zoomCurrent = e->pos();
        const int left   = grat_ll.x();
        const int right  = grat_ll.x() + grat_sz.x();
        const int top    = height() - (grat_ll.y() + grat_sz.y());
        const int bottom = height() - grat_ll.y();
        m_zoomCurrent.setX(qBound(left, m_zoomCurrent.x(), right));
        m_zoomCurrent.setY(qBound(top,  m_zoomCurrent.y(), bottom));
        scheduleUpdate();
        e->accept();
        return;
    }
    if (m_selecting) {
        m_selEnd = e->pos();
        scheduleUpdate();
        e->accept();
        return;
    }

    if (!caps.hoverHint) {
        QOpenGLWidget::mouseMoveEvent(e);
        return;
    }

    // hover tooltip → az / el / id
    layoutGrat();
    const double t0 = viewTimeStart();
    const double t1 = viewTimeStop();
    const double f0 = viewFreqMin();
    const double f1 = viewFreqMax();
    const double tSpan = qMax(1e-12, t1 - t0);
    const double fSpan = qMax(1e-12, f1 - f0);
    const qint64 now = m_clock.elapsed();
    double bestD2 = 12.0 * 12.0;
    bool found = false;
    Sample nearest;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        pruneLocked(now);
        for (const Sample &s : m_samples) {
            const double xn = (s.timeSec - t0) / tSpan;
            const double yn = (s.freqHz  - f0) / fSpan;
            if (xn < 0.0 || xn > 1.0 || yn < 0.0 || yn > 1.0)
                continue;
            const double px = grat_ll.x() + xn * grat_sz.x();
            const double py = height() - (grat_ll.y() + yn * grat_sz.y());
            const double dx = px - e->pos().x();
            const double dy = py - e->pos().y();
            const double d2 = dx * dx + dy * dy;
            if (d2 < bestD2) {
                bestD2 = d2;
                nearest = s;
                found = true;
            }
        }
    }

    if (found) {
        const QString tip = tr("ID: %1\nAz: %2°\nEl: %3°\nFreq: %4\nTime: %5 s")
            .arg(nearest.id.isEmpty() ? QStringLiteral("—") : nearest.id)
            .arg(nearest.az, 0, 'f', 2)
            .arg(nearest.el, 0, 'f', 2)
            .arg(PlotFrequency(nearest.freqHz).GetFreqString(4, true))
            .arg(nearest.timeSec, 0, 'f', 3);
        QToolTip::showText(e->globalPos(), tip, this);
    } else {
        QToolTip::hideText();
    }
    QOpenGLWidget::mouseMoveEvent(e);
}

void TimeFreqPlot::mouseReleaseEvent(QMouseEvent *e)
{
    if (m_panning && e->button() == Qt::MiddleButton) {
        m_panning = false;
        unsetCursor();
        scheduleUpdate();
        e->accept();
        return;
    }

    if (m_zoomDragging && e->button() == Qt::LeftButton) {
        m_zoomDragging = false;
        m_zoomCurrent = e->pos();
        unsetCursor();
        applyZoomRect(QRect(m_zoomOrigin, m_zoomCurrent).normalized());
        scheduleUpdate();
        e->accept();
        return;
    }

    if (m_selecting && e->button() == Qt::LeftButton) {
        m_selEnd = e->pos();
        m_selecting = false;
        unsetCursor();
        scheduleUpdate();

        QRect sel = QRect(m_selStart, m_selEnd).normalized();
        const int gx = grat_ll.x();
        const int gy = height() - (grat_ll.y() + grat_sz.y());
        const int gw = grat_sz.x();
        const int gh = grat_sz.y();
        if (m_selectMode == SelectMode::TimeBand) {
            sel.setTop(gy);
            sel.setBottom(gy + gh);
        } else if (m_selectMode == SelectMode::FreqBand) {
            sel.setLeft(gx);
            sel.setRight(gx + gw);
        }
        if (sel.width() < 3 || sel.height() < 3) {
            e->accept();
            return;
        }

        layoutGrat();
        const double t0 = viewTimeStart();
        const double t1 = viewTimeStop();
        const double f0 = viewFreqMin();
        const double f1 = viewFreqMax();
        const double tSpan = qMax(1e-12, t1 - t0);
        const double fSpan = qMax(1e-12, f1 - f0);
        const qint64 now = m_clock.elapsed();

        // map pixel rect → time/freq range
        const double selT0 = t0 + double(sel.left()  - gx) / gw * tSpan;
        const double selT1 = t0 + double(sel.right() - gx) / gw * tSpan;
        const double selF1 = f1 - double(sel.top()    - gy) / gh * fSpan;
        const double selF0 = f1 - double(sel.bottom() - gy) / gh * fSpan;

        QVector<Sample> hit;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            pruneLocked(now);
            hit.reserve(int(m_samples.size()));
            for (const Sample &s : m_samples) {
                if (s.timeSec < selT0 || s.timeSec > selT1)
                    continue;
                if (s.freqHz  < selF0 || s.freqHz  > selF1)
                    continue;
                hit.push_back(s);
            }
        }
        emit rangeSelected(selT0, selT1, selF0, selF1);
        emit pointsSelected(hit);
        e->accept();
        return;
    }
    QOpenGLWidget::mouseReleaseEvent(e);
}

void TimeFreqPlot::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton
            && (displayZoomActive() || !m_zoomStack.isEmpty())) {
        zoomBack();
        e->accept();
        return;
    }
    // double-click with no zoom → jump back to live
    if (e->button() == Qt::LeftButton && !m_followLive) {
        setFollowLive(true);
        e->accept();
        return;
    }
    Plot::mouseDoubleClickEvent(e);
}

void TimeFreqPlot::wheelEvent(QWheelEvent *e)
{
    if (displayZoomActive()) {
        QOpenGLWidget::wheelEvent(e);
        return;
    }

    layoutGrat();
    const QRect plotRect(grat_ll.x(),
                         height() - (grat_ll.y() + grat_sz.y()),
                         grat_sz.x(), grat_sz.y());
    if (!plotRect.contains(e->pos())) {
        QOpenGLWidget::wheelEvent(e);
        return;
    }

    // Horizontal-ish scroll of time: one notch ≈ 10% of view span
    const double steps = e->angleDelta().y() / 120.0;
    if (qFuzzyIsNull(steps)) {
        QOpenGLWidget::wheelEvent(e);
        return;
    }
    const double delta = -steps * m_viewSpanSec * 0.10;
    scrollTimeBy(delta);
    e->accept();
}

void TimeFreqPlot::contextMenuEvent(QContextMenuEvent *e)
{
    if (displayZoomActive() || !m_zoomStack.isEmpty()) {
        e->accept();
        return;
    }
    QMenu menu(this);
    menu.addAction(tr("Clear points"), this, &TimeFreqPlot::clearSamples);
    if (!m_followLive)
        menu.addAction(tr("Follow live"), this, &TimeFreqPlot::followLive);
    if (caps.styleDialog)
        menu.addAction(tr("Preferences…"), this, &TimeFreqPlot::openStyleDialog);
    menu.exec(e->globalPos());
}

// ---------------------------------------------------------------------------
void TimeFreqPlot::openStyleDialog()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Time–Frequency Plot Preferences"));
    auto *lay = new QVBoxLayout(&dlg);

    auto *hist = new QDoubleSpinBox(&dlg);
    hist->setRange(0.5, 86400.0);
    hist->setDecimals(1);
    hist->setSuffix(tr(" s"));
    hist->setValue(m_historySec);
    hist->setToolTip(tr("How long samples are kept in memory (history buffer)."));
    lay->addWidget(new QLabel(tr("History duration (buffer)"), &dlg));
    lay->addWidget(hist);

    auto *viewSpan = new QDoubleSpinBox(&dlg);
    viewSpan->setRange(0.1, 86400.0);
    viewSpan->setDecimals(1);
    viewSpan->setSuffix(tr(" s"));
    viewSpan->setValue(m_viewSpanSec);
    viewSpan->setToolTip(tr("Width of the visible time window on screen."));
    lay->addWidget(new QLabel(tr("Visible time span (view)"), &dlg));
    lay->addWidget(viewSpan);

    // keep view ≤ history while editing
    auto syncViewMax = [hist, viewSpan]() {
        viewSpan->setMaximum(hist->value());
        if (viewSpan->value() > hist->value())
            viewSpan->setValue(hist->value());
    };
    QObject::connect(hist, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                     &dlg, [syncViewMax](double) { syncViewMax(); });
    syncViewMax();

    auto *radius = new QDoubleSpinBox(&dlg);
    radius->setRange(1.5, 16.0);
    radius->setSingleStep(0.5);
    radius->setValue(double(m_radiusPx));
    lay->addWidget(new QLabel(tr("Point size"), &dlg));
    lay->addWidget(radius);

    auto *maxPts = new QSpinBox(&dlg);
    maxPts->setRange(50, 500000);
    maxPts->setValue(m_maxPoints);
    lay->addWidget(new QLabel(tr("Max points"), &dlg));
    lay->addWidget(maxPts);

    auto *autoF = new QCheckBox(tr("Auto frequency range"), &dlg);
    autoF->setChecked(m_autoFreq);
    lay->addWidget(autoF);

    auto *follow = new QCheckBox(tr("Follow live time"), &dlg);
    follow->setChecked(m_followLive);
    follow->setToolTip(tr("When on, the right edge tracks wall-clock time even if no data arrives."));
    lay->addWidget(follow);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted)
        return;

    setHistoryDurationSec(hist->value());
    setViewSpanSec(viewSpan->value());
    setPointRadiusPx(float(radius->value()));
    setMaxPoints(maxPts->value());
    setAutoFrequencyRange(autoF->isChecked());
    setFollowLive(follow->isChecked());
    savePrefs();
}

void TimeFreqPlot::loadPrefs()
{
    QSettings s;
    s.beginGroup(QStringLiteral("TimeFreqPlot"));
    m_historySec  = s.value(QStringLiteral("historySec"), m_historySec).toDouble();
    m_viewSpanSec = s.value(QStringLiteral("viewSpanSec"), m_viewSpanSec).toDouble();
    if (m_viewSpanSec > m_historySec)
        m_viewSpanSec = m_historySec;
    m_followLive  = s.value(QStringLiteral("followLive"), m_followLive).toBool();
    m_radiusPx    = float(s.value(QStringLiteral("radiusPx"), double(m_radiusPx)).toDouble());
    m_maxPoints   = s.value(QStringLiteral("maxPoints"), m_maxPoints).toInt();
    m_autoFreq    = s.value(QStringLiteral("autoFreq"), m_autoFreq).toBool();
    s.endGroup();

    if (m_liveBtn) {
        QSignalBlocker b(m_liveBtn);
        m_liveBtn->setChecked(m_followLive);
    }
}

void TimeFreqPlot::savePrefs() const
{
    QSettings s;
    s.beginGroup(QStringLiteral("TimeFreqPlot"));
    s.setValue(QStringLiteral("historySec"),  m_historySec);
    s.setValue(QStringLiteral("viewSpanSec"), m_viewSpanSec);
    s.setValue(QStringLiteral("followLive"),  m_followLive);
    s.setValue(QStringLiteral("radiusPx"),    double(m_radiusPx));
    s.setValue(QStringLiteral("maxPoints"),   m_maxPoints);
    s.setValue(QStringLiteral("autoFreq"),    m_autoFreq);
    s.endGroup();
}
