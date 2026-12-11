#pragma once

#include <QFlags>
#include <limits>

#include "rendergraph/node.h"
#include "util/class.h"
#include "waveform/renderers/waveformrenderersignalbase.h"

class WaveformWidgetRenderer;

namespace allshader {
class WaveformRendererSignalBase;
} // namespace allshader

class allshader::WaveformRendererSignalBase : public ::WaveformRendererSignalBase {
  public:
    void draw(QPainter* painter, QPaintEvent* event) override final;

    static constexpr float m_maxValue{static_cast<float>(std::numeric_limits<uint8_t>::max())};

    explicit WaveformRendererSignalBase(WaveformWidgetRenderer* waveformWidget,
            ::WaveformRendererSignalBase::Options options);

    virtual bool supportsSlip() const {
        return false;
    }

  public slots:
    void setAxesColor(const QColor& axesColor);
    void setColor(const QColor& lowColor);
    void setLowColor(const QColor& lowColor);
    void setMidColor(const QColor& midColor);
    void setHighColor(const QColor& highColor);

    void setIgnoreStem(bool value) {
        m_ignoreStem = value;
    }

  public:
    /// The power each band (0..1) is raised to before its gain: below 1 the quiet mids and highs
    /// are lifted (the Stage profile); 1 = as it is. Only the filtered renderers use it.
    void setBandCurves(float low, float mid, float high) {
        m_bandCurve[0] = low;
        m_bandCurve[1] = mid;
        m_bandCurve[2] = high;
    }
    /// One band (0 = low, 1 = mid, 2 = high) of setBandCurves()
    void setBandCurve(int band, float curve) {
        if (band >= 0 && band < 3) {
            m_bandCurve[band] = curve;
        }
    }

  protected:
    bool m_ignoreStem;
    float m_bandCurve[3]{1.f, 1.f, 1.f};

    DISALLOW_COPY_AND_ASSIGN(WaveformRendererSignalBase);
};
