#ifndef PLOT_H
#define PLOT_H

#include <QObject>
#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QFont>
#include <QFontMetrics>
#include <QFontDatabase>
#include <QFontInfo>
#include <QThread>
#include <QTimer>
#include <QMenu>
#include <QApplication>
#include <QTime>
#include <QMatrix4x4>
#include <QPainter>
#include <QPen>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>

#include <mutex>
#include <memory>
#include <queue>
#include <vector>

#include "plot_types.h"

#define MAX_WATERFALL_LINES 256

enum TextAlignment {
    LEFT_ALIGNED,
    RIGHT_ALIGNED,
    CENTER_ALIGNED
};

struct RenderString {
    QString str;
    QPoint pos;
    TextAlignment alignment;
    QFont font;
    QColor color;
};

template<class Type>
inline bool clamp(Type &val, Type min, Type max) {
    if(val < min) { val = min; return true; }
    if(val > max) { val = max; return true; }
    return false;
}

class GLFont {
public:
    GLFont(int size, const QString &family = "", int weight = QFont::Normal, bool italic = false) :
        _font(family.isEmpty() ? QFont("Arial", size, weight, italic) : QFont(family, size, weight, italic)),
        _fontMetrics(_font)
    {
        if (family.isEmpty() || !QFontInfo(_font).exactMatch()) {
            _font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
            _font.setPointSize(size);
            _font.setWeight(weight);
            _font.setItalic(italic);
        }

        _font.setStyleStrategy(QFont::PreferAntialias);
        _font.setHintingPreference(QFont::PreferNoHinting);
        _fontMetrics = QFontMetrics(_font);
    }
    ~GLFont() {}

    const QFont& font() const { return _font; }
    const QFontMetrics& fontMetrics() const { return _fontMetrics; }

    int getTextWidth(const QString &s) const {
        return plotTextWidth(_fontMetrics, s);
    }

    int getTextHeight() const {
        return _fontMetrics.ascent() + _fontMetrics.descent();
    }

    void setFont(QFont font) { _font = font; _fontMetrics = QFontMetrics(font); }
private:
    QFont _font;
    QFontMetrics _fontMetrics;
};

struct LabelInfo {
    float positionRatio;
    QColor color;
    const char* text;
    QColor textColor;
    bool hasBorder;
    QColor borderColor;
    float borderWidth;
    float cornerRadius;
    int priority;

    LabelInfo()
        : positionRatio(0.0f)
        , color(Qt::white)
        , text(nullptr)
        , textColor(Qt::black)
        , hasBorder(false)
        , borderColor(Qt::gray)
        , borderWidth(1.0f)
        , cornerRadius(3.0f)
        , priority(0) {}

    LabelInfo(float ratio, const QColor& col, const char* txt = nullptr)
        : positionRatio(ratio)
        , color(col)
        , text(txt)
        , textColor(Qt::black)
        , hasBorder(false)
        , borderColor(Qt::gray)
        , borderWidth(1.0f)
        , cornerRadius(3.0f)
        , priority(0) {}

    LabelInfo(float ratio, const QColor& col, const char* txt,
              const QColor& txtCol, bool border = false,
              const QColor& borderCol = Qt::gray, float borderW = 1.0f,
              float radius = 3.0f, int prio = 0)
        : positionRatio(ratio)
        , color(col)
        , text(txt)
        , textColor(txtCol)
        , hasBorder(border)
        , borderColor(borderCol)
        , borderWidth(borderW)
        , cornerRadius(radius)
        , priority(prio) {}
};

using GLVector = std::vector<float>;

class Plot : public QOpenGLWidget, protected QOpenGLFunctions
{
    friend class SwapThread;
public:

    explicit Plot(QWidget *parent = nullptr);
    ~Plot() override;

    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int w, int h) override;

    void scheduleUpdate();

    void setLiveRefresh(bool on, int intervalMs = 33);
    /** Pause continuous GL refresh (e.g. while a context menu is open). */
    void pauseLiveRefresh(bool paused);
    bool isLiveRefreshPaused() const { return m_liveRefreshPaused; }

    /** Optional one-time menu flag polish (safe, once). */
    void preparePlotContextMenu(QMenu *menu);
    /**
     * Show plot context actions without a native QMenu popup.
     * Native QMenu over QOpenGLWidget forces DWM/FBO recomposition lag on Windows.
     * This uses a plain QWidget overlay on the top-level window (Spike-style).
     */
    void openPlotContextMenu(QMenu *menu, const QPoint &globalPos);


    void setScale(const PlotScale &s);
    void setScale(double centerHz, double spanHz, double refLevel, double div);


    void setFrequencyScale(double centerHz, double spanHz);
    const PlotScale &scale() const { return m_scale; }
    PlotScale &scale() { return m_scale; }


    void setColors(const PlotColors &c);
    const PlotColors &colors() const { return m_colors; }
    PlotColors &colors() { return m_colors; }
    void loadColors(const QString &iniPath = QString());
    void saveColors(const QString &iniPath = QString()) const;


    void loadPrefs();
    void savePrefs() const;



    static void setPlotStyleSheet(const QString &css);

    static bool setPlotStyleSheetFromFile(const QString &filePath);

    static void useApplicationStyleSheet();
    static QString plotStyleSheet();

    static void applyPlotStyleSheet(QWidget *w);


    static void preparePlotDialog(QWidget *dialog, QWidget *parent = nullptr);



    static void applySpectrumDialogObjectNames(QWidget *root);



    void setPrefsInstanceId(const QString &id);
    QString prefsInstanceId() const { return m_prefsInstanceId; }


    void setPrefsKind(PlotPrefsKind kind);
    PlotPrefsKind prefsKind() const { return m_prefsKind; }



    void ensureLiveRefresh();



    QImage capturePlotImage();

    void savePlotImage(const QString &prefix = QStringLiteral("plot"),
                       double centerHz = 0.0);
    QString imageSaveDirectory() const;
    static QString formatCenterForFileName(double centerHz);
    static QString makeImageFileName(const QString &prefix, double centerHz = 0.0);

    bool pointInGrat(const QPoint &p) const {
        return QRect(grat_ul.x(), height() - grat_ul.y(),
                     grat_sz.x(), grat_sz.y()).contains(p);
    }

    bool pointInRect(const QPoint &p, QRect newRect) const {
        return newRect.contains(p);
    }

    void drawString(QPainter &painter,
                    const QString &s,
                    QPoint p,
                    TextAlignment alignment);
    void drawString(QPainter &painter,
                    const QString &s,
                    int x, int y,
                    TextAlignment alignment);
    void drawString(const QString &s,
                    int x, int y,
                    TextAlignment alignment,
                    QFont font, QColor color);
    void drawString(const QString &s,
                    QPoint point,
                    TextAlignment alignment,
                    QFont font, QColor color);

    void setGraticuleDimensions(QPoint bottomLeft, QPoint size)
    {
        grat_ll = bottomLeft;
        grat_sz = size;
        grat_ul.setX(grat_ll.x());
        grat_ul.setY(grat_ll.y() + grat_sz.y());
    }

    void setGraticuleDimensions(int left, int bottom, int width, int height)
    {
        setGraticuleDimensions(QPoint(left, bottom), QPoint(width, height));
    }

    void addTextToRender(const QString &str,
                         const QPoint &pos,
                         const TextAlignment alignment,
                         const QFont &font,
                         const QColor &color);

    void drawTextQueue(QPainter &p);

    void normalize_trace(const float *sweepMin,
                         const float *sweepMax,
                         int length,
                         GLVector &v,
                         QPoint grat_size,
                         PlotAmplitude refLevel,
                         double dBdiv);

    GLuint get_texture_from_file(const QString &file_name);

    QPoint toPainterCoords(const QPoint &glPoint);
    QPoint toOpenGLCoords(const QPoint &painterPoint);

    void point2Scale(QPoint p, PlotFrequency &f, PlotAmplitude &amp);
    void point2Scale(QPoint p, PlotAmplitude &amp);

    int getYPos(PlotAmplitude p);
    int getYPos(double ampVal) { return getYPos(PlotAmplitude(ampVal)); }
    int getXPos(PlotFrequency p);
    int getXPos(double hz) { return getXPos(PlotFrequency(hz)); }


    void setDisplayZoom(bool enabled, double startHz, double stopHz, double ref, double div);
    void clearDisplayZoom();
    bool displayZoomActive() const { return m_dispZoom; }
    double displayZoomStart() const { return m_dispStart; }
    double displayZoomStop()  const { return m_dispStop; }
    double displayZoomRef()   const { return m_dispRef; }
    double displayZoomDiv()   const { return m_dispDiv; }


    QOpenGLShaderProgram *getTraceShader() { return traceShader; }
    QOpenGLShaderProgram *getBasicShader() { return basicShader; }
    void setGlowEffectEnabled(bool enabled) { enableGlowEffect = enabled; }

public:
    void setupOrthoProjection(int w, int h);
    void restoreProjection();

    void resetGLStateBeforePainter();
    void drawLine(float x1, float y1, float x2, float y2, const QColor &color, float width = 1.5f);
    void drawPolygon(const std::vector<float> &vertices, const QColor &color, bool fill = true);
    void drawRect(float x, float y, float w, float h, const QColor &color, bool fill = true, float borderWidth = 1.0f);
    void drawTexturedRect(float x, float y, float w, float h, GLuint texture);


    void drawTraceWithShader(GLVector &v, QColor color, float lineWidth = 1.6f, bool withGlow = true);


    void uploadAndDraw(const float *data, int floatCount, GLenum mode,
                       QOpenGLShaderProgram *shader);

protected:
    void initShaders();


    void drawLines(const float *data, int vertexCount, const QColor &color, float width = 1.5f);

public:
    QPoint grat_ll;
    QPoint grat_ul;
    QPoint grat_sz;

    std::mutex drawMutex;


    QOpenGLShaderProgram *traceShader = nullptr;
    QOpenGLShaderProgram *basicShader = nullptr;


    QOpenGLBuffer m_scratchVbo;
    int           m_scratchVboCapacity = 0;


    GLVector m_scratchTrace;
    GLVector m_scratchLine;


    bool m_renderDirty = false;
    QTimer *m_uiRefreshTimer = nullptr;
    QTimer *m_liveRefreshTimer = nullptr;
    bool m_liveRefreshPaused = false;
    bool m_liveRefreshWanted = false;
    int m_liveRefreshIntervalMs = 33;
    bool enableGlowEffect = false;  // Spike: clean thin trace, no glow


    QMatrix4x4 projectionMatrix;

protected:
    PlotScale  m_scale;
    PlotColors m_colors;
    PlotPrefsKind m_prefsKind = PlotPrefsKind::Shared;
    QString       m_prefsInstanceId;


    void onPlotShown();

private:
    std::queue<RenderString*> textQueue;

    bool m_dispZoom = false;
    double m_dispStart = 0.0;
    double m_dispStop  = 0.0;
    double m_dispRef   = 0.0;
    double m_dispDiv   = 10.0;
};

#endif
