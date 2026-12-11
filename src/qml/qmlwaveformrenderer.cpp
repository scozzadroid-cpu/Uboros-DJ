#include "qml/qmlwaveformrenderer.h"

#include <qapplication.h>
#include <qfileinfo.h>
#include <qglobal.h>
#include <qlist.h>

#include <atomic>
#include <memory>

#include "moc_qmlwaveformrenderer.cpp"
#include "qml/qmlwaveformhotcuelabels.h"
#include "util/assert.h"
#include "waveform/renderers/allshader/waveformrenderbeat.h"
#include "waveform/renderers/allshader/waveformrendererendoftrack.h"
#include "qml/qmlconfigproxy.h"
#include "waveform/renderers/allshader/waveformrendererfiltered.h"
#include "waveform/renderers/allshader/waveformrendererfilteredgpu.h"
#include "waveform/renderers/allshader/waveformrendererhsv.h"
#include "waveform/renderers/allshader/waveformrendererpreroll.h"
#include "waveform/renderers/allshader/waveformrendererrgb.h"
#include "waveform/renderers/allshader/waveformrenderersignalbase.h"
#include "waveform/renderers/allshader/waveformrenderersimple.h"
#ifdef __STEM__
#include "waveform/renderers/allshader/waveformrendererstem.h"
#endif
#include "waveform/renderers/allshader/waveformrendermark.h"
#include "waveform/renderers/allshader/waveformrendermarkrange.h"

namespace mixxx {
namespace qml {

QmlWaveformRendererMark::QmlWaveformRendererMark()
        : m_playMarkerPosition(0.5),
          m_defaultMark(nullptr),
          m_untilMark(std::make_unique<QmlWaveformUntilMark>()) {
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererEndOfTrack::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRendererEndOfTrack>(waveformWidget);

    pRenderer->setColor(m_color);
    pRenderer->setEndOfTrackWarningTime(m_endOfTrackWarningTime);
    connect(this,
            &QmlWaveformRendererEndOfTrack::colorChanged,
            pRenderer.get(),
            &allshader::WaveformRendererEndOfTrack::setColor);
    connect(this,
            &QmlWaveformRendererEndOfTrack::endOfTrackWarningTimeChanged,
            pRenderer.get(),
            &allshader::WaveformRendererEndOfTrack::setEndOfTrackWarningTime);
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererPreroll::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRendererPreroll>(
            waveformWidget, m_position);
    pRenderer->setColor(m_color);
    connect(this,
            &QmlWaveformRendererPreroll::colorChanged,
            pRenderer.get(),
            &allshader::WaveformRendererPreroll::setColor);
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

void QmlWaveformRendererSignal::setup(
        allshader::WaveformRendererSignalBase* pRenderer) const {
    pRenderer->setAxesColor(m_axesColor);
    pRenderer->setLowColor(m_lowColor);
    pRenderer->setMidColor(m_midColor);
    pRenderer->setHighColor(m_highColor);
    connect(this,
            &QmlWaveformRendererSignal::axesColorChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setAxesColor);
    connect(this,
            &QmlWaveformRendererSignal::lowColorChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setLowColor);
    connect(this,
            &QmlWaveformRendererSignal::midColorChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setMidColor);
    connect(this,
            &QmlWaveformRendererSignal::highColorChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setHighColor);

    pRenderer->setAllChannelVisualGain(m_gainAll);
    pRenderer->setLowVisualGain(m_gainLow);
    pRenderer->setMidVisualGain(m_gainMid);
    pRenderer->setHighVisualGain(m_gainHigh);
    connect(this,
            &QmlWaveformRendererSignal::gainAllChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setAllChannelVisualGain);
    connect(this,
            &QmlWaveformRendererSignal::gainLowChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setLowVisualGain);
    connect(this,
            &QmlWaveformRendererSignal::gainMidChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setMidVisualGain);
    connect(this,
            &QmlWaveformRendererSignal::gainHighChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setHighVisualGain);
    pRenderer->setIgnoreStem(m_ignoreStem);
    connect(this,
            &QmlWaveformRendererSignal::ignoreStemChanged,
            pRenderer,
            &allshader::WaveformRendererSignalBase::setIgnoreStem);
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererRGB::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRendererRGB>(
            waveformWidget, m_position, m_options);

    setup(pRenderer.get());
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererFiltered::create(
        WaveformWidgetRenderer* waveformWidget) const {
    // Drawn by the GPU unless the user (or the first start check) chose the
    // CPU, see WaveformRendererFilteredGpu. Not for the split stereo signal
    if (mixxx::qml::QmlConfigProxy::useWaveformGpu() &&
            !m_options.testFlag(::WaveformRendererSignalBase::Option::SplitStereoSignal)) {
        auto pRenderer = std::make_unique<allshader::WaveformRendererFilteredGpu>(
                waveformWidget, m_options);
        setup(pRenderer.get());
        setBandCurves(pRenderer.get());
        return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
    }
    // Not stacked: the second argument is bRgbStacked (it was given
    // m_ignoreStem, which setup() sets below)
    auto pRenderer = std::make_unique<allshader::WaveformRendererFiltered>(
            waveformWidget, false, m_options);

    setup(pRenderer.get());
    setBandCurves(pRenderer.get());
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

void QmlWaveformRendererFiltered::setBandCurves(allshader::WaveformRendererSignalBase* pRenderer) const {
    pRenderer->setBandCurves(static_cast<float>(m_curveLow),
            static_cast<float>(m_curveMid),
            static_cast<float>(m_curveHigh));
    // The renderer is owned by the scene graph (and lives in its thread), the QML object may be
    // gone first: each lambda takes the value from the signal and touches nothing else of the
    // sender, as the other renderers of this file do
    connect(this, &QmlWaveformRendererFiltered::curveLowChanged, pRenderer, [pRenderer](double curve) {
        pRenderer->setBandCurve(0, static_cast<float>(curve));
    });
    connect(this, &QmlWaveformRendererFiltered::curveMidChanged, pRenderer, [pRenderer](double curve) {
        pRenderer->setBandCurve(1, static_cast<float>(curve));
    });
    connect(this, &QmlWaveformRendererFiltered::curveHighChanged, pRenderer, [pRenderer](double curve) {
        pRenderer->setBandCurve(2, static_cast<float>(curve));
    });
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererHSV::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRendererHSV>(
            waveformWidget, m_options);

    pRenderer->setAxesColor(m_axesColor);
    pRenderer->setColor(m_color);
    pRenderer->setIgnoreStem(m_ignoreStem);
    pRenderer->setAllChannelVisualGain(m_gainAll);
    pRenderer->setLowVisualGain(m_gainLow);
    pRenderer->setMidVisualGain(m_gainMid);
    pRenderer->setHighVisualGain(m_gainHigh);
    connect(this,
            &QmlWaveformRendererHSV::gainAllChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setAllChannelVisualGain);
    connect(this,
            &QmlWaveformRendererHSV::gainLowChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setLowVisualGain);
    connect(this,
            &QmlWaveformRendererHSV::gainMidChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setMidVisualGain);
    connect(this,
            &QmlWaveformRendererHSV::gainHighChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setHighVisualGain);
    connect(this,
            &QmlWaveformRendererHSV::axesColorChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setAxesColor);
    connect(this,
            &QmlWaveformRendererHSV::colorChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setColor);
    connect(this,
            &QmlWaveformRendererHSV::ignoreStemChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setIgnoreStem);
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererSimple::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRendererSimple>(
            waveformWidget, m_options);

    pRenderer->setAxesColor(m_axesColor);
    pRenderer->setColor(m_color);
    pRenderer->setAllChannelVisualGain(m_gain);
    pRenderer->setIgnoreStem(m_ignoreStem);
    connect(this,
            &QmlWaveformRendererSimple::axesColorChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setAxesColor);
    connect(this,
            &QmlWaveformRendererSimple::colorChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setColor);
    connect(this,
            &QmlWaveformRendererSimple::gainChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setAllChannelVisualGain);
    connect(this,
            &QmlWaveformRendererSimple::ignoreStemChanged,
            pRenderer.get(),
            &allshader::WaveformRendererSignalBase::setIgnoreStem);
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererBeat::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRenderBeat>(
            waveformWidget, m_position);
    // The slots must not capture the unique_ptr (moved out of this function
    // below, a reference to it would dangle) but the renderer it holds
    allshader::WaveformRenderBeat* pBeat = pRenderer.get();
    waveformWidget->setDisplayBeatGridAlpha(m_color.alphaF() * 100);
    pBeat->setColor(m_color.rgb());
    pBeat->setTickHeight(static_cast<float>(m_tickHeight));
    connect(this,
            &QmlWaveformRendererBeat::colorChanged,
            pBeat,
            [waveformWidget, pBeat](const QColor& color) {
                waveformWidget->setDisplayBeatGridAlpha(color.alphaF() * 100);
                pBeat->setColor(color.rgb());
            });
    connect(this,
            &QmlWaveformRendererBeat::tickHeightChanged,
            pBeat,
            [pBeat](double height) {
                pBeat->setTickHeight(static_cast<float>(height));
            });
    return QmlWaveformRendererFactory::Renderer{pBeat, std::move(pRenderer)};
}

QmlWaveformRendererFactory::Renderer QmlWaveformRendererMarkRange::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRenderMarkRange>(
            waveformWidget);

    for (auto* pMark : std::as_const(m_ranges)) {
        pRenderer->addRange(WaveformMarkRange(
                waveformWidget->getGroup(),
                pMark->color(),
                pMark->disabledColor(),
                pMark->opacity(),
                pMark->disabledOpacity(),
                pMark->durationTextColor(),
                pMark->startControl(),
                pMark->endControl(),
                pMark->enabledControl(),
                pMark->visibilityControl(),
                pMark->durationTextLocation()));
    }
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}

#ifdef __STEM__
QmlWaveformRendererFactory::Renderer QmlWaveformRendererStem::create(
        WaveformWidgetRenderer* waveformWidget) const {
    auto pRenderer = std::make_unique<allshader::WaveformRendererStem>(
            waveformWidget, m_position);

    pRenderer->setAllChannelVisualGain(m_gainAll);
    pRenderer->setSplitStemTracks(m_splitStemTracks);
    connect(this,
            &QmlWaveformRendererStem::gainAllChanged,
            pRenderer.get(),
            &allshader::WaveformRendererStem::setAllChannelVisualGain);
    connect(this,
            &QmlWaveformRendererStem::splitStemTracksChanged,
            pRenderer.get(),
            &allshader::WaveformRendererStem::setSplitStemTracks);
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}
#endif

QmlWaveformRendererFactory::Renderer QmlWaveformRendererMark::create(
        WaveformWidgetRenderer* waveformWidget) const {
    VERIFY_OR_DEBUG_ASSERT(!!m_untilMark) {
        return QmlWaveformRendererFactory::Renderer{};
    }
    auto pRenderer = std::make_unique<allshader::WaveformRenderMark>(waveformWidget,
            ::WaveformRendererAbstract::Play);

    // Before the marks draw their first image (they do it when they are
    // shown, after this)
    g_hotcueLabelStyle.store(m_hotcueLabels == QLatin1String("letter") ? 1
                    : m_hotcueLabels == QLatin1String("name")          ? 2
                                                                       : 0,
            std::memory_order_relaxed);

    pRenderer->setPlayMarkerForegroundColor(m_playMarkerColor);
    pRenderer->setPlayMarkerBackgroundColor(m_playMarkerBackground);
    waveformWidget->setPlayMarkerPosition(m_playMarkerPosition);

    pRenderer->setUntilMarkShowBeats(m_untilMark->showBeats());
    pRenderer->setUntilMarkShowTime(m_untilMark->showTime());
    pRenderer->setUntilMarkAlign(m_untilMark->align());
    pRenderer->setUntilMarkTextSize(m_untilMark->textSize());
    pRenderer->setUntilMarkTextHeightLimit(m_untilMark->textHeightLimit());

    connect(m_untilMark.get(),
            &QmlWaveformUntilMark::showTimeChanged,
            pRenderer.get(),
            &allshader::WaveformRenderMark::setUntilMarkShowTime);
    connect(m_untilMark.get(),
            &QmlWaveformUntilMark::showBeatsChanged,
            pRenderer.get(),
            &allshader::WaveformRenderMark::setUntilMarkShowBeats);
    connect(m_untilMark.get(),
            &QmlWaveformUntilMark::alignChanged,
            pRenderer.get(),
            &allshader::WaveformRenderMark::setUntilMarkAlign);
    connect(m_untilMark.get(),
            &QmlWaveformUntilMark::textSizeChanged,
            pRenderer.get(),
            &allshader::WaveformRenderMark::setUntilMarkTextSize);

    connect(this,
            &QmlWaveformRendererMark::playMarkerColorChanged,
            pRenderer.get(),
            &allshader::WaveformRenderMark::setPlayMarkerForegroundColor);
    connect(this,
            &QmlWaveformRendererMark::playMarkerBackgroundChanged,
            pRenderer.get(),
            &allshader::WaveformRenderMark::setPlayMarkerBackgroundColor);
    connect(this,
            &QmlWaveformRendererMark::playMarkerPositionChanged,
            pRenderer.get(),
            [waveformWidget](double value) {
                waveformWidget->setPlayMarkerPosition(value);
            });

    // The initialisation is closely inspired from WaveformMarkSet::setup
    int priority = 0;
    for (const auto* pMark : std::as_const(m_marks)) {
        pRenderer->addMark(WaveformMarkPointer(new WaveformMark(
                waveformWidget->getGroup(),
                pMark->control(),
                pMark->visibilityControl(),
                pMark->textColor(),
                pMark->align(),
                pMark->text(),
                pMark->pixmap().toLocalFile(),
                pMark->icon().toLocalFile(),
                pMark->color(),
                priority,
                Cue::kNoHotCue,
                {},
                pMark->endPixmap().toLocalFile(),
                pMark->endIcon().toLocalFile(),
                pMark->disabledOpacity(),
                pMark->enabledOpacity())));
        priority--;
    }
    const auto* pMark = defaultMark();
    if (pMark != nullptr) {
        const QString pixmap = pMark->pixmap().toLocalFile();
        const QString endPixmap = pMark->endPixmap().toLocalFile();
        const QString icon = pMark->icon().toLocalFile();
        const QString endIcon = pMark->endIcon().toLocalFile();
        // FIXME: the following checks should be done on the WaveformMarker
        // setter (depends of #14515)
        if (!pixmap.isEmpty() && !QFileInfo::exists(pixmap)) {
            qmlEngine(this)->throwError(tr("Cannot find the marker pixmap") + " \"" + pixmap + '"');
        }

        if (!endPixmap.isEmpty() && !QFileInfo::exists(endPixmap)) {
            qmlEngine(this)->throwError(tr("Cannot find the marker endPixmap") +
                    " \"" + endPixmap + '"');
        }

        if (!icon.isEmpty() && !QFileInfo::exists(icon)) {
            qmlEngine(this)->throwError(tr("Cannot find the marker icon") + " \"" + icon + '"');
        }

        // The default mark's icons may be templates ("jump_%1.svg") that are
        // filled in per hotcue later: only check plain file names.
        if (!endIcon.isEmpty() && !endIcon.contains(QStringLiteral("%1")) &&
                !QFileInfo::exists(endIcon)) {
            qmlEngine(this)->throwError(tr("Cannot find the marker endIcon") +
                    " \"" + endIcon + '"');
        }
        pRenderer->setDefaultMark(
                waveformWidget->getGroup(),
                WaveformMarkSet::DefaultMarkerStyle{
                        pMark->control(),
                        pMark->visibilityControl(),
                        pMark->textColor(),
                        pMark->align(),
                        pMark->text(),
                        pixmap,
                        endPixmap,
                        icon,
                        endIcon,
                        pMark->color(),
                        pMark->enabledOpacity(),
                        pMark->disabledOpacity(),
                });
    }
    return QmlWaveformRendererFactory::Renderer{pRenderer.get(), std::move(pRenderer)};
}
} // namespace qml
} // namespace mixxx
