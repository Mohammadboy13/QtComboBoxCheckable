#include "plot.h"
#include <QOpenGLTexture>
#include <QImage>
#include <QDebug>
#include <cmath>
#include <QScreen>
#include <QWindow>
#include <QApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QTimer>
#include <QMenu>
#include <QHideEvent>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QEvent>
#include <QAction>
#include <QCursor>
#include <QFrame>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QTextStream>
#include <QPainter>
#include <QPen>
#include <QBrush>
#include <QPaintEngine>

#include <QDialog>
#include <QPalette>
#include <QGroupBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QToolButton>
#include <QLabel>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QTreeWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QString>

static const char* traceVertexShaderSrc = R"(
#version 330 core
layout(location = 0) in vec2 position;
uniform mat4 matrix;
uniform float time;
out float vAlpha;
void main() {
    gl_Position = matrix * vec4(position, 0.0, 1.0);

    vAlpha = 0.82 + 0.18 * sin(position.x * 35.0 + time * 1.2);
}
)";

static const char* traceFragmentShaderSrc = R"(
#version 330 core
uniform vec3 color;
uniform float alpha;
uniform float glowIntensity;
in float vAlpha;
out vec4 fragColor;
void main() {
    float a = alpha * (0.72 + vAlpha * 0.28);

    vec3 finalColor = color + vec3(0.18, 0.12, 0.07) * glowIntensity;
    fragColor = vec4(finalColor, clamp(a, 0.0, 1.0));
}
)";

static const char* basicVertexShaderSrc = R"(
#version 330 core
layout(location = 0) in vec2 position;
uniform mat4 matrix;
void main() {
    gl_Position = matrix * vec4(position, 0.0, 1.0);
}
)";

static const char* basicFragmentShaderSrc = R"(
#version 330 core
uniform vec4 color;
out vec4 fragColor;
void main() {
    fragColor = color;
}
)";

Plot::Plot(QWidget *parent)
    : QOpenGLWidget(parent)
    , traceShader(nullptr)
    , basicShader(nullptr)
{
    setAutoFillBackground(false);




    m_uiRefreshTimer = new QTimer(this);
    m_uiRefreshTimer->setSingleShot(true);
    m_uiRefreshTimer->setInterval(16);

    m_uiRefreshTimer->setTimerType(Qt::PreciseTimer);
    QObject::connect(m_uiRefreshTimer, &QTimer::timeout, this, [this]() {
        if (m_renderDirty) {
            m_renderDirty = false;
            if (isVisible() && isValid())
                QOpenGLWidget::update();
        }
    });

    // Inherit global defaultFormat from main (opaque, GL 3.3).
    // Keep alpha at 0 so translucent liner/highlight blends against plot background
    // only — never the desktop compositor.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    format.setVersion(3, 3);
    format.setSamples(0);
    format.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    format.setSwapInterval(1);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(0);
    format.setAlphaBufferSize(0);
    setFormat(format);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAutoFillBackground(false);
}

Plot::~Plot()
{
    makeCurrent();
    if (m_scratchVbo.isCreated())
        m_scratchVbo.destroy();
    delete traceShader;
    delete basicShader;
    doneCurrent();
}

static QString g_plotStyleSheet;

void Plot::setPlotStyleSheet(const QString &css)
{
    g_plotStyleSheet = css;
}

bool Plot::setPlotStyleSheetFromFile(const QString &filePath)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    g_plotStyleSheet = QString::fromUtf8(f.readAll());
    return true;
}

void Plot::useApplicationStyleSheet()
{
    if (qApp)
        g_plotStyleSheet = qApp->styleSheet();
}

QString Plot::plotStyleSheet()
{

    if (!g_plotStyleSheet.isEmpty())
        return g_plotStyleSheet;
    return qApp ? qApp->styleSheet() : QString();
}

void Plot::applyPlotStyleSheet(QWidget *w)
{
    if (!w)
        return;
    const QString sheet = plotStyleSheet();
    if (sheet.isEmpty())
        return;
    const QString cur = w->styleSheet();
    if (cur.contains(QStringLiteral("/*plot-app-style*/")))
        return;
    w->setStyleSheet(cur + QStringLiteral("\n/*plot-app-style*/\n") + sheet);
}

void Plot::setPrefsInstanceId(const QString &id)
{
    const QString trimmed = id.trimmed();
    if (trimmed == m_prefsInstanceId)
        return;
    m_prefsInstanceId = trimmed;

    loadPrefs();
}

void Plot::setPrefsKind(PlotPrefsKind kind)
{
    if (kind == m_prefsKind)
        return;
    m_prefsKind = kind;
    loadPrefs();
}

void Plot::loadPrefs()
{
    m_colors.Load(m_prefsKind, m_prefsInstanceId);
}

void Plot::savePrefs() const
{
    m_colors.Save(m_prefsKind, m_prefsInstanceId);
}

void Plot::ensureLiveRefresh()
{
    if (m_liveRefreshPaused)
        return;
    if (!m_liveRefreshTimer) {
        setLiveRefresh(true, 33);
        return;
    }
    if (!m_liveRefreshTimer->isActive() && isVisible())
        m_liveRefreshTimer->start();
}

void Plot::onPlotShown()
{
    ensureLiveRefresh();
    scheduleUpdate();
}

void Plot::applySpectrumDialogObjectNames(QWidget *root)
{
    if (!root)
        return;


    if (qobject_cast<QDialog *>(root)) {
        if (root->objectName().isEmpty()
                || root->objectName() == QLatin1String("Center_Widget"))
            root->setObjectName(QStringLiteral("Center_Widget"));
    }

    const auto children = root->findChildren<QWidget *>();
    for (QWidget *w : children) {
        if (!w)
            continue;

        if (!w->objectName().isEmpty())
            continue;

        if (qobject_cast<QToolButton *>(w))
            continue;
        if (qobject_cast<QTreeWidget *>(w) || qobject_cast<QTableWidget *>(w))
            continue;
        if (qobject_cast<QHeaderView *>(w))
            continue;
        if (qobject_cast<QDialogButtonBox *>(w))
            continue;

        if (qobject_cast<QGroupBox *>(w)) {
            w->setObjectName(QStringLiteral("SH_Group"));
        } else if (qobject_cast<QCheckBox *>(w)) {
            w->setObjectName(QStringLiteral("Config_CheckBox"));
        } else if (qobject_cast<QLineEdit *>(w)) {
            w->setObjectName(QStringLiteral("Config_LineEdite"));
        } else if (qobject_cast<QComboBox *>(w)) {
            w->setObjectName(QStringLiteral("My_ComboBox"));
        } else if (qobject_cast<QDoubleSpinBox *>(w) || qobject_cast<QSpinBox *>(w)) {
            w->setObjectName(QStringLiteral("Config_SpinBox"));
        } else if (qobject_cast<QPushButton *>(w)) {
            w->setObjectName(QStringLiteral("Center_QPushButton"));
        } else if (qobject_cast<QLabel *>(w)) {
            w->setObjectName(QStringLiteral("Config_Label"));
        }
    }
}

void Plot::preparePlotDialog(QWidget *dialog, QWidget *parent)
{
    if (!dialog)
        return;

    // Single style source: application stylesheet only (themes/spike_*.css via qApp).
    // Do NOT set per-widget QCheckBox stylesheets — they override indicator colors
    // and produce mixed blue/teal checkboxes.
    if (g_plotStyleSheet.isEmpty() && qApp && !qApp->styleSheet().isEmpty())
        g_plotStyleSheet = qApp->styleSheet();

    dialog->setStyleSheet(QString());  // clear local overrides; inherit qApp sheet
    applySpectrumDialogObjectNames(dialog);

QWidget *anchor = parent;
    if (!anchor)
        anchor = dialog->parentWidget();
    if (anchor) {

        QWidget *top = anchor->window() ? anchor->window() : anchor;
        const QRect pr = top->frameGeometry();
        dialog->adjustSize();
        const QRect dr = dialog->frameGeometry();
        dialog->move(pr.center() - QPoint(dr.width() / 2, dr.height() / 2));
    } else if (QApplication::primaryScreen()) {
        const QRect sr = QApplication::primaryScreen()->availableGeometry();
        dialog->adjustSize();
        const QRect dr = dialog->frameGeometry();
        dialog->move(sr.center() - QPoint(dr.width() / 2, dr.height() / 2));
    }
}

void Plot::initializeGL()
{
    initializeOpenGLFunctions();

    const char *verStr = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const char *venStr = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    const char *renStr = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    qDebug() << "Plot::initializeGL() - OpenGL initialized";
    qDebug() << "OpenGL Version :" << verStr;
    qDebug() << "OpenGL Vendor  :" << venStr;
    qDebug() << "OpenGL Renderer:" << renStr;

    // Microsoft "GDI Generic" = software OpenGL 1.1 (no real GPU driver).
    {
        static bool s_warned = false;
        const QString ren = QString::fromLatin1(renStr ? renStr : "");
        const QString ver = QString::fromLatin1(verStr ? verStr : "");
        const QString ven = QString::fromLatin1(venStr ? venStr : "");
        const bool isGdi = ren.contains(QStringLiteral("GDI Generic"), Qt::CaseInsensitive)
                || (ven.contains(QStringLiteral("Microsoft"), Qt::CaseInsensitive)
                    && ver.startsWith(QStringLiteral("1.")));
        if (isGdi && !s_warned) {
            s_warned = true;
            qWarning() << "No hardware OpenGL driver (GDI Generic). Install GPU drivers.";
            const QString msg =
                QStringLiteral("OpenGL is running as Microsoft GDI Generic (version %1).\n\n"
                               "This is software-only OpenGL 1.1. The plot needs a real GPU "
                               "driver (OpenGL 3.3+).\n\n"
                               "Fix:\n"
                               "- Install/update NVIDIA, AMD, or Intel graphics drivers\n"
                               "- If Remote Desktop/VM: enable GPU / 3D acceleration\n"
                               "- Avoid pure software adapters\n\n"
                               "Renderer: %2").arg(ver, ren);
            QMessageBox::warning(nullptr, QStringLiteral("OpenGL driver"), msg);
        }
    }

    glEnable(GL_MULTISAMPLE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LINE_SMOOTH);
    glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
    glEnable(GL_POLYGON_SMOOTH);
    glHint(GL_POLYGON_SMOOTH_HINT, GL_NICEST);
    glEnable(GL_POINT_SMOOTH);
    glHint(GL_POINT_SMOOTH_HINT, GL_NICEST);

    glClearColor(0.05f, 0.05f, 0.08f, 1.0f);
    glClearDepth(1.0);
    glDepthFunc(GL_LEQUAL);

    initShaders();
}

void Plot::initShaders()
{

    traceShader = new QOpenGLShaderProgram(this);
    if (!traceShader->addShaderFromSourceCode(QOpenGLShader::Vertex, traceVertexShaderSrc)) {
        qWarning() << "Trace vertex shader error:" << traceShader->log();
    }
    if (!traceShader->addShaderFromSourceCode(QOpenGLShader::Fragment, traceFragmentShaderSrc)) {
        qWarning() << "Trace fragment shader error:" << traceShader->log();
    }
    traceShader->bindAttributeLocation("position", 0);
    if (!traceShader->link()) {
        qWarning() << "Trace shader link error:" << traceShader->log();
    }


    basicShader = new QOpenGLShaderProgram(this);
    if (!basicShader->addShaderFromSourceCode(QOpenGLShader::Vertex, basicVertexShaderSrc)) {
        qWarning() << "Basic vertex shader error:" << basicShader->log();
    }
    if (!basicShader->addShaderFromSourceCode(QOpenGLShader::Fragment, basicFragmentShaderSrc)) {
        qWarning() << "Basic fragment shader error:" << basicShader->log();
    }
    basicShader->bindAttributeLocation("position", 0);
    if (!basicShader->link()) {
        qWarning() << "Basic shader link error:" << basicShader->log();
    }
}

void Plot::paintGL()
{

}

void Plot::resizeGL(int w, int h)
{
    glViewport(0, 0, w, h);
    setupOrthoProjection(w, h);
}

void Plot::scheduleUpdate()
{
    m_renderDirty = true;
    if (m_uiRefreshTimer && !m_uiRefreshTimer->isActive())
        m_uiRefreshTimer->start();
    ensureLiveRefresh();
}

void Plot::setLiveRefresh(bool on, int intervalMs)
{
    m_liveRefreshWanted = on;
    m_liveRefreshIntervalMs = qMax(15, intervalMs);
    if (!m_liveRefreshTimer) {
        m_liveRefreshTimer = new QTimer(this);
        m_liveRefreshTimer->setTimerType(Qt::PreciseTimer);
        QObject::connect(m_liveRefreshTimer, &QTimer::timeout, this, [this]() {
            if (m_liveRefreshPaused)
                return;
            if (isVisible() && isValid())
                QOpenGLWidget::update();
        });
    }
    m_liveRefreshTimer->setInterval(m_liveRefreshIntervalMs);
    if (on && !m_liveRefreshPaused) {
        if (!m_liveRefreshTimer->isActive())
            m_liveRefreshTimer->start();
    } else {
        m_liveRefreshTimer->stop();
    }
}

void Plot::pauseLiveRefresh(bool paused)
{
    // Kept for optional use; context menus must NOT pause the plot.
    m_liveRefreshPaused = paused;
    if (paused) {
        if (m_liveRefreshTimer)
            m_liveRefreshTimer->stop();
        if (m_uiRefreshTimer)
            m_uiRefreshTimer->stop();
    } else {
        if (m_liveRefreshWanted && m_liveRefreshTimer) {
            m_liveRefreshTimer->setInterval(m_liveRefreshIntervalMs);
            if (!m_liveRefreshTimer->isActive())
                m_liveRefreshTimer->start();
        }
        if (m_renderDirty && m_uiRefreshTimer && !m_uiRefreshTimer->isActive())
            m_uiRefreshTimer->start();
    }
}

// ---------------------------------------------------------------------------
// Non-native overlay menu for OpenGL plots (avoids QMenu HWND / FBO stall)
// ---------------------------------------------------------------------------
class PlotOverlayMenu final : public QFrame
{
public:
    explicit PlotOverlayMenu(QWidget *host)
        : QFrame(host)
    {
        setObjectName(QStringLiteral("PlotOverlayMenu"));
        setFocusPolicy(Qt::StrongFocus);
        setFrameShape(QFrame::StyledPanel);
        setFrameShadow(QFrame::Raised);
        setAutoFillBackground(true);

        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(4, 4, 4, 4);
        m_layout->setSpacing(1);

        // Inherit app theme; provide a solid fallback so text is readable
        setStyleSheet(QStringLiteral(
            "QFrame#PlotOverlayMenu {"
            "  background-color: palette(window);"
            "  border: 1px solid palette(mid);"
            "  border-radius: 4px;"
            "}"
            "QFrame#PlotOverlayMenu QToolButton {"
            "  text-align: left;"
            "  padding: 4px 14px 4px 10px;"
            "  border: none;"
            "  background: transparent;"
            "  color: palette(window-text);"
            "}"
            "QFrame#PlotOverlayMenu QToolButton:hover {"
            "  background-color: palette(highlight);"
            "  color: palette(highlighted-text);"
            "  border-radius: 3px;"
            "}"
            "QFrame#PlotOverlayMenu QFrame#PlotOverlaySep {"
            "  background-color: palette(mid);"
            "  max-height: 1px;"
            "  margin: 3px 6px;"
            "}"
        ));

        hide();
        qApp->installEventFilter(this);
    }

    ~PlotOverlayMenu() override
    {
        if (qApp)
            qApp->removeEventFilter(this);
    }

    void popupFromMenu(QMenu *menu, const QPoint &globalPos)
    {
        if (!menu)
            return;

        // Rebuild content from current QAction list (menus are rebuilt rarely)
        while (QLayoutItem *it = m_layout->takeAt(0)) {
            if (QWidget *w = it->widget())
                delete w;
            delete it;
        }

        const QList<QAction *> acts = menu->actions();
        for (QAction *act : acts) {
            if (!act)
                continue;
            if (act->isSeparator()) {
                auto *sep = new QFrame(this);
                sep->setObjectName(QStringLiteral("PlotOverlaySep"));
                sep->setFrameShape(QFrame::HLine);
                sep->setFixedHeight(1);
                m_layout->addWidget(sep);
                continue;
            }
            if (!act->isVisible())
                continue;

            auto *btn = new QToolButton(this);
            btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
            btn->setText(act->text());
            btn->setEnabled(act->isEnabled());
            btn->setMinimumWidth(140);
            btn->setAutoRaise(true);
            QObject::connect(btn, &QToolButton::clicked, this, [this, act]() {
                hide();
                if (act)
                    act->trigger();
            });
            m_layout->addWidget(btn);
        }

        adjustSize();

        QWidget *host = parentWidget();
        if (!host)
            host = window();
        QPoint local = globalPos;
        if (host)
            local = host->mapFromGlobal(globalPos);

        // Keep fully inside host
        if (host) {
            const int maxX = qMax(0, host->width() - width() - 2);
            const int maxY = qMax(0, host->height() - height() - 2);
            local.setX(qBound(0, local.x(), maxX));
            local.setY(qBound(0, local.y(), maxY));
        }

        move(local);
        show();
        raise();
        setFocus(Qt::PopupFocusReason);
    }

protected:
    void hideEvent(QHideEvent *e) override
    {
        QFrame::hideEvent(e);
    }

    bool eventFilter(QObject *obj, QEvent *e) override
    {
        if (!isVisible())
            return QFrame::eventFilter(obj, e);

        if (e->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(e);
            const QPoint g = me->globalPos();
            const QRect globalRect(mapToGlobal(QPoint(0, 0)), size());
            if (!globalRect.contains(g))
                hide();
        } else if (e->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(e);
            if (ke->key() == Qt::Key_Escape)
                hide();
        } else if (e->type() == QEvent::ApplicationDeactivate) {
            hide();
        }
        return QFrame::eventFilter(obj, e);
    }

private:
    QVBoxLayout *m_layout = nullptr;
};

void Plot::preparePlotContextMenu(QMenu *menu)
{
    if (!menu || menu->property(QByteArrayLiteral("_plotMenuPrepared")).toBool())
        return;
    // Keep QMenu as action container only — never show it as a native popup over GL.
    menu->setProperty(QByteArrayLiteral("_plotMenuPrepared"), true);
}

void Plot::openPlotContextMenu(QMenu *menu, const QPoint &globalPos)
{
    if (!menu)
        return;
    if (!menu->property(QByteArrayLiteral("_plotMenuPrepared")).toBool())
        preparePlotContextMenu(menu);

    // Host = top-level window client area (NOT this QOpenGLWidget).
    // Overlay is a normal child widget → no extra HWND, no FBO composition stall.
    QWidget *host = window();
    if (!host)
        host = this;

    PlotOverlayMenu *overlay = host->findChild<PlotOverlayMenu *>(
        QStringLiteral("PlotOverlayMenu"), Qt::FindDirectChildrenOnly);
    if (!overlay) {
        overlay = new PlotOverlayMenu(host);
    }
    overlay->popupFromMenu(menu, globalPos);
}


QString Plot::imageSaveDirectory() const
{
    QString dir = m_colors.imageSavePath.trimmed();
    if (dir.isEmpty())
        dir = PlotColors::settingsDir() + QStringLiteral("/Images");
    QDir().mkpath(dir);
    return dir;
}

void Plot::setScale(const PlotScale &s)
{
    m_scale = s;
    scheduleUpdate();
}

void Plot::setScale(double centerHz, double spanHz, double refLevel, double div)
{
    m_scale.centerHz = centerHz;
    m_scale.spanHz   = spanHz;
    m_scale.refLevel = refLevel;
    m_scale.div      = div;
    scheduleUpdate();
}

void Plot::setFrequencyScale(double centerHz, double spanHz)
{
    m_scale.centerHz = centerHz;
    m_scale.spanHz   = spanHz;
    scheduleUpdate();
}

void Plot::setColors(const PlotColors &c)
{
    m_colors = c;
    scheduleUpdate();
}

void Plot::loadColors(const QString &iniPath)
{
    m_colors.Load(iniPath);
    scheduleUpdate();
}

void Plot::saveColors(const QString &iniPath) const
{
    m_colors.Save(iniPath);
}

QString Plot::formatCenterForFileName(double centerHz)
{
    if (centerHz <= 0.0)
        return QString();
    const double a = std::fabs(centerHz);
    if (a >= 1e9)
        return QStringLiteral("%1GHz").arg(centerHz / 1e9, 0, 'f', 6);
    if (a >= 1e6)
        return QStringLiteral("%1MHz").arg(centerHz / 1e6, 0, 'f', 6);
    if (a >= 1e3)
        return QStringLiteral("%1kHz").arg(centerHz / 1e3, 0, 'f', 3);
    return QStringLiteral("%1Hz").arg(centerHz, 0, 'f', 1);
}

QString Plot::makeImageFileName(const QString &prefix, double centerHz)
{
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    const QString cf = formatCenterForFileName(centerHz);
    QString base = prefix;
    if (base.isEmpty())
        base = QStringLiteral("plot");

    for (QChar ch : QStringLiteral("\\/:*?\"<>|"))
        base.replace(ch, QLatin1Char('_'));
    if (!cf.isEmpty())
        return QStringLiteral("%1_%2_%3.png").arg(base, cf, ts);
    return QStringLiteral("%1_%2.png").arg(base, ts);
}

QImage Plot::capturePlotImage()
{
    if (!isValid() || width() <= 0 || height() <= 0)
        return QImage();


    makeCurrent();
    repaint();
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);










    QWidget *top = window();
    if (!top)
        top = this;

    QScreen *sc = nullptr;
    if (top->windowHandle())
        sc = top->windowHandle()->screen();
    if (!sc)
        sc = QGuiApplication::primaryScreen();
    if (!sc)
        return QImage();

    QPixmap full;
    if (top->winId())
        full = sc->grabWindow(top->winId());


    if (full.isNull() || full.width() <= 1 || full.height() <= 1) {
        const QPoint g = mapToGlobal(QPoint(0, 0));
        const qreal dpr = devicePixelRatioF();
        full = sc->grabWindow(
            0,
            int(std::lround(g.x() * dpr)),
            int(std::lround(g.y() * dpr)),
            qMax(1, int(std::lround(width()  * dpr))),
            qMax(1, int(std::lround(height() * dpr))));
        if (!full.isNull() && full.width() > 1) {
            QImage img = full.toImage();
            if (img.format() != QImage::Format_RGB888)
                img = img.convertToFormat(QImage::Format_RGB888);
            img.setDevicePixelRatio(dpr);
            return img;
        }

        makeCurrent();
        QImage fb = grabFramebuffer();
        if (!fb.isNull()) {
            if (fb.format() != QImage::Format_RGB888)
                fb = fb.convertToFormat(QImage::Format_RGB888);
            fb.setDevicePixelRatio(devicePixelRatioF());
        }
        return fb;
    }




    const QPoint topLeft = mapTo(top, QPoint(0, 0));
    QRect src(topLeft, QSize(width(), height()));
    src = src.intersected(QRect(QPoint(0, 0), full.size()));
    if (src.isEmpty())
        return QImage();

    const QPixmap cropped = full.copy(src);
    if (cropped.isNull())
        return QImage();

    QImage img = cropped.toImage();
    if (img.format() != QImage::Format_RGB888)
        img = img.convertToFormat(QImage::Format_RGB888);

    const qreal dpr = (full.devicePixelRatio() > 0.0)
                          ? full.devicePixelRatio()
                          : devicePixelRatioF();
    img.setDevicePixelRatio(dpr);
    return img;
}

void Plot::savePlotImage(const QString &prefix, double centerHz)
{
    const QString dir = imageSaveDirectory();
    const QString suggested = dir + QLatin1Char('/') + makeImageFileName(prefix, centerHz);

    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Save Image"),
        suggested,
        QStringLiteral("PNG Image (*.png);;JPEG Image (*.jpg *.jpeg)"));
    if (path.isEmpty())
        return;

    QString out = path;
    if (QFileInfo(out).suffix().isEmpty())
        out += QStringLiteral(".png");


    {
        const QString chosenDir = QFileInfo(out).absolutePath();
        if (!chosenDir.isEmpty() && chosenDir != m_colors.imageSavePath) {
            m_colors.imageSavePath = chosenDir;
            savePrefs();
        }
    }

    const QImage img = capturePlotImage();
    if (img.isNull())
        return;

    const bool jpeg = out.endsWith(QStringLiteral(".jpg"), Qt::CaseInsensitive)
                   || out.endsWith(QStringLiteral(".jpeg"), Qt::CaseInsensitive);

    img.save(out, jpeg ? "JPEG" : "PNG", jpeg ? 98 : -1);
}

void Plot::setupOrthoProjection(int w, int h)
{
    projectionMatrix.setToIdentity();
    projectionMatrix.ortho(0.0f, float(w), 0.0f, float(h), -1.0f, 1.0f);

    if (basicShader && basicShader->isLinked()) {
        basicShader->bind();
        basicShader->setUniformValue("matrix", projectionMatrix);
        basicShader->release();
    }
    if (traceShader && traceShader->isLinked()) {
        traceShader->bind();
        traceShader->setUniformValue("matrix", projectionMatrix);
        traceShader->release();
    }
}

void Plot::restoreProjection()
{

}

void Plot::resetGLStateBeforePainter()
{

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_LINE_SMOOTH);
    glDisable(GL_POLYGON_SMOOTH);
    glDisable(GL_MULTISAMPLE);
    glDisable(GL_LINE_STIPPLE);
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0.0, double(width()), 0.0, double(height()), -1.0, 1.0);
    glViewport(0, 0, width(), height());
    glLineWidth(1.0f);
    glColor4f(1.f, 1.f, 1.f, 1.f);
}

void Plot::uploadAndDraw(const float *data, int floatCount, GLenum mode,
                         QOpenGLShaderProgram *shader)
{
    if (!data || floatCount < 2 || !shader || !shader->isLinked())
        return;

    const int bytes = floatCount * int(sizeof(float));
    if (!m_scratchVbo.isCreated()) {
        m_scratchVbo = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
        m_scratchVbo.create();
        m_scratchVbo.setUsagePattern(QOpenGLBuffer::StreamDraw);
        m_scratchVboCapacity = 0;
    }
    m_scratchVbo.bind();

    if (bytes > m_scratchVboCapacity) {
        m_scratchVbo.allocate(data, bytes);
        m_scratchVboCapacity = bytes;
    } else {
        m_scratchVbo.write(0, data, bytes);
    }

    shader->enableAttributeArray(0);
    shader->setAttributeBuffer(0, GL_FLOAT, 0, 2);
    glDrawArrays(mode, 0, floatCount / 2);
    shader->disableAttributeArray(0);
    m_scratchVbo.release();
}

void Plot::drawTraceWithShader(GLVector &v, QColor color, float lineWidth, bool withGlow)
{
    if (v.size() < 4) return;

    QOpenGLShaderProgram *shader = (withGlow && enableGlowEffect && traceShader) ? traceShader : basicShader;
    if (!shader || !shader->isLinked()) return;

    shader->bind();
    shader->setUniformValue("matrix", projectionMatrix);

    if (withGlow && enableGlowEffect && shader == traceShader) {
        shader->setUniformValue("color", QVector3D(color.redF(), color.greenF(), color.blueF()));
        shader->setUniformValue("glowIntensity", 0.55f);
        shader->setUniformValue("time", float(QTime::currentTime().msecsSinceStartOfDay()) * 0.001f);
    } else {
        shader->setUniformValue("color", QVector4D(color.redF(), color.greenF(), color.blueF(), 0.92f));
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_LINE_SMOOTH);
    glEnable(GL_MULTISAMPLE);

    const int floatCount = static_cast<int>(v.size());


    if (withGlow && enableGlowEffect && shader == traceShader) {
        glLineWidth(lineWidth * 2.2f);
        shader->setUniformValue("alpha", 0.12f);
        uploadAndDraw(v.data(), floatCount, GL_LINE_STRIP, shader);

        glLineWidth(lineWidth * 1.5f);
        shader->setUniformValue("alpha", 0.28f);
        uploadAndDraw(v.data(), floatCount, GL_LINE_STRIP, shader);
    }

    glLineWidth(std::max(1.0f, lineWidth));
    if (shader == traceShader)
        shader->setUniformValue("alpha", 0.95f);
    uploadAndDraw(v.data(), floatCount, GL_LINE_STRIP, shader);

    shader->release();
}

void Plot::drawLine(float x1, float y1, float x2, float y2, const QColor &color, float width)
{
    if (!basicShader || !basicShader->isLinked()) return;

    float vertices[] = { x1, y1, x2, y2 };

    basicShader->bind();
    basicShader->setUniformValue("matrix", projectionMatrix);
    basicShader->setUniformValue("color", QVector4D(color.redF(), color.greenF(), color.blueF(), color.alphaF()));

    glEnable(GL_BLEND);
    glEnable(GL_LINE_SMOOTH);
    glLineWidth(width);
    uploadAndDraw(vertices, 4, GL_LINES, basicShader);
    basicShader->release();
}

void Plot::drawLines(const float *data, int vertexCount, const QColor &color, float width)
{
    if (!basicShader || !basicShader->isLinked() || vertexCount < 2 || !data) return;

    basicShader->bind();
    basicShader->setUniformValue("matrix", projectionMatrix);
    basicShader->setUniformValue("color", QVector4D(color.redF(), color.greenF(), color.blueF(), color.alphaF()));

    glEnable(GL_BLEND);
    glEnable(GL_LINE_SMOOTH);
    glLineWidth(width);
    uploadAndDraw(data, vertexCount * 2, GL_LINES, basicShader);
    basicShader->release();
}

void Plot::drawPolygon(const std::vector<float> &vertices, const QColor &color, bool fill)
{
    if (vertices.size() < 6 || !basicShader || !basicShader->isLinked()) return;

    basicShader->bind();
    basicShader->setUniformValue("matrix", projectionMatrix);
    QColor c = color;
    const float a = c.alphaF();
    basicShader->setUniformValue("color", QVector4D(c.redF(), c.greenF(), c.blueF(),
                                                    a > 0.0f ? a : 1.0f));

    glEnable(GL_BLEND);
    GLenum mode = fill ? GL_TRIANGLE_FAN : GL_LINE_LOOP;
    uploadAndDraw(vertices.data(), static_cast<int>(vertices.size()), mode, basicShader);
    basicShader->release();
}

void Plot::drawRect(float x, float y, float w, float h, const QColor &color, bool fill, float borderWidth)
{
    std::vector<float> vertices = {
        x,     y,
        x + w, y,
        x + w, y + h,
        x,     y + h
    };

    drawPolygon(vertices, color, fill);

    if (!fill && borderWidth > 0.0f) {
        drawLine(x,     y,     x + w, y,     color, borderWidth);
        drawLine(x + w, y,     x + w, y + h, color, borderWidth);
        drawLine(x + w, y + h, x,     y + h, color, borderWidth);
        drawLine(x,     y + h, x,     y,     color, borderWidth);
    }
}

void Plot::drawTexturedRect(float x, float y, float w, float h, GLuint texture)
{

    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, texture);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(x,     y);
    glTexCoord2f(1, 0); glVertex2f(x + w, y);
    glTexCoord2f(1, 1); glVertex2f(x + w, y + h);
    glTexCoord2f(0, 1); glVertex2f(x,     y + h);
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

void Plot::drawString(QPainter &painter, const QString &s, QPoint p, TextAlignment alignment)
{
    if (alignment == RIGHT_ALIGNED) {
        p -= QPoint(plotTextWidth(painter.fontMetrics(), s), 0);
    } else if (alignment == CENTER_ALIGNED) {
        p -= QPoint(plotTextWidth(painter.fontMetrics(), s) / 2, 0);
    }
    painter.drawText(p, s);
}

void Plot::drawString(QPainter &painter, const QString &s, int x, int y, TextAlignment alignment)
{
    drawString(painter, s, QPoint(x, y), alignment);
}

void Plot::drawString(const QString &s, int x, int y, TextAlignment alignment, QFont font, QColor color)
{
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    QPainter p;
    p.begin(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    p.setPen(QPen(color));
    p.setFont(font);
    drawString(p, s, x, y, alignment);
    p.end();
    glPopAttrib();
}

void Plot::drawString(const QString &s, QPoint point, TextAlignment alignment, QFont font, QColor color)
{
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    QPainter p;
    p.begin(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    p.setPen(QPen(color));
    p.setFont(font);
    drawString(p, s, point, alignment);
    p.end();
    glPopAttrib();
}

void Plot::addTextToRender(const QString &str, const QPoint &pos,
                           const TextAlignment alignment, const QFont &font,
                           const QColor &color)
{
    RenderString *rs = new RenderString;
    rs->str = str;
    rs->pos = pos;
    rs->alignment = alignment;
    rs->font = font;
    rs->color = color;
    textQueue.push(rs);
}

void Plot::drawTextQueue(QPainter &p)
{
    while (!textQueue.empty()) {
        RenderString *rs = textQueue.front();
        textQueue.pop();
        p.setFont(rs->font);
        p.setPen(QPen(rs->color));
        drawString(p, rs->str, rs->pos, rs->alignment);
        delete rs;
    }
}

void Plot::normalize_trace(const float *sweepMin,
                           const float *sweepMax,
                           int length,
                           GLVector &v,
                           QPoint grat_size,
                           PlotAmplitude refLevel,
                           double dBdiv)
{
    v.clear();
    if (length <= 0 || grat_size.x() <= 0) return;
    if (!sweepMin || !sweepMax) return;



    const int W = grat_size.x();
    if (W < 1) return;


    const double ref    = refLevel.ConvertToUnits(PlotAmpUnits::DBM).Val();
    const double botRef = ref - 10.0 * dBdiv;
    const double yScale = (dBdiv > 1e-12) ? (1.0 / (10.0 * dBdiv)) : 1.0;

    auto toY = [&](double amp) -> float {

        double y = yScale * (amp - botRef);



        if (y < -1.0) y = -1.0;
        if (y >  2.0) y =  2.0;
        return float(y);
    };


    auto emitCol = [&](float xNorm, float yMin, float yMax) {
        v.push_back(xNorm);
        v.push_back(yMin);
        v.push_back(xNorm);
        v.push_back(yMax);
    };

    if (length <= W) {

        v.reserve(static_cast<size_t>(length) * 4);
        if (length == 1) {
            emitCol(0.0f, toY(sweepMin[0]), toY(sweepMax[0]));
            return;
        }
        for (int i = 0; i < length; ++i) {
            const float x = float(i) / float(length - 1);
            float yMax = toY(sweepMax[i]);
            float yMin = toY(sweepMin[i]);
            if (yMax < yMin)
                std::swap(yMin, yMax);
            emitCol(x, yMin, yMax);
        }
        return;
    }





    v.reserve(static_cast<size_t>(W) * 4);

    int i0 = 0;
    for (int p = 0; p < W; ++p) {

        int i1 = int((static_cast<long long>(p + 1) * length) / W);
        if (i1 <= i0)
            i1 = i0 + 1;
        if (i1 > length)
            i1 = length;

        float minVal = sweepMin[i0];
        float maxVal = sweepMax[i0];
        for (int i = i0 + 1; i < i1; ++i) {
            const float mn = sweepMin[i];
            const float mx = sweepMax[i];
            if (mn < minVal) minVal = mn;
            if (mx > maxVal) maxVal = mx;
        }


        const float x = (W == 1) ? 0.0f
                                 : (float(p) + 0.5f) / float(W);
        float yMin = toY(minVal);
        float yMax = toY(maxVal);
        if (yMax < yMin)
            std::swap(yMin, yMax);
        emitCol(x, yMin, yMax);

        i0 = i1;
    }
}

GLuint Plot::get_texture_from_file(const QString &file_name)
{
    QImage image(file_name);
    if (image.isNull()) return 0;
    image = image.convertToFormat(QImage::Format_RGB888);

    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, image.width(), image.height(), 0,
                 GL_RGB, GL_UNSIGNED_BYTE, image.bits());
    glGenerateMipmap(GL_TEXTURE_2D);
    return t;
}

QPoint Plot::toPainterCoords(const QPoint &glPoint)
{
    return QPoint(glPoint.x(), height() - glPoint.y() - 1);
}

QPoint Plot::toOpenGLCoords(const QPoint &painterPoint)
{
    return QPoint(painterPoint.x(), height() - painterPoint.y() - 1);
}

void Plot::setDisplayZoom(bool enabled, double startHz, double stopHz, double ref, double div)
{
    m_dispZoom = enabled;
    if (enabled) {
        if (stopHz < startHz)
            std::swap(startHz, stopHz);
        m_dispStart = startHz;
        m_dispStop  = stopHz;
        m_dispRef   = ref;
        m_dispDiv   = (div > 1e-9) ? div : 1e-9;
    }
}

void Plot::clearDisplayZoom()
{
    m_dispZoom = false;
}

void Plot::point2Scale(QPoint p, PlotFrequency &f, PlotAmplitude &amp)
{
    f = PlotFrequency(0.0);
    amp = PlotAmplitude(0.0);
    if (!pointInGrat(p) || grat_sz.x() <= 0 || grat_sz.y() <= 0)
        return;

    const double start = m_dispZoom ? m_dispStart : m_scale.startHz();
    double span  = m_dispZoom ? (m_dispStop - m_dispStart) : m_scale.spanHz;
    if (span < 1e-15)
        span = 1.0;
    const double ref   = m_dispZoom ? m_dispRef : m_scale.refLevel;
    const double div   = m_dispZoom ? m_dispDiv : m_scale.div;

    const double xScale = span / grat_sz.x();
    const double x = start + xScale * (p.x() - grat_ll.x());


    const double yScale = (div * 10.0) / grat_sz.y();
    const double y = ref - (p.y() - (height() - grat_ul.y())) * yScale;

    f   = PlotFrequency(x);
    amp = PlotAmplitude(y, m_scale.ampUnits);
}

void Plot::point2Scale(QPoint p, PlotAmplitude &amp)
{
    amp = PlotAmplitude(0.0);
    if (grat_sz.y() <= 0)
        return;

    const double ref = m_dispZoom ? m_dispRef : m_scale.refLevel;
    const double div = m_dispZoom ? m_dispDiv : m_scale.div;
    const double yScale = (div * 10.0) / grat_sz.y();
    const double y = ref - (p.y() - (height() - grat_ul.y())) * yScale;
    amp = PlotAmplitude(y, m_scale.ampUnits);
}

int Plot::getYPos(PlotAmplitude p)
{
    if (grat_sz.y() <= 0)
        return 0;
    const double ref = m_dispZoom ? m_dispRef : m_scale.refLevel;
    const double div = m_dispZoom ? m_dispDiv : m_scale.div;
    const double yScale = (div * 10.0) / grat_sz.y();
    return int((ref - p.Val()) / yScale) + (height() - grat_ul.y());
}

int Plot::getXPos(PlotFrequency p)
{
    if (grat_sz.x() <= 0)
        return 0;
    const double start = m_dispZoom ? m_dispStart : m_scale.startHz();
    double span = m_dispZoom ? (m_dispStop - m_dispStart) : m_scale.spanHz;
    if (span < 1e-15)
        span = 1.0;
    const double xScale = span / grat_sz.x();
    return int((static_cast<double>(p) - start) / xScale) + grat_ll.x();
}
