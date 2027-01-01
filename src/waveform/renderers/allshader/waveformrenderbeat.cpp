#include "waveform/renderers/allshader/waveformrenderbeat.h"

#include <QDomNode>

#include <algorithm>

#include "moc_waveformrenderbeat.cpp"
#include "rendergraph/geometry.h"
#include "rendergraph/material/unicolormaterial.h"
#include "rendergraph/vertexupdaters/vertexupdater.h"
#include "skin/legacy/skincontext.h"
#include "track/track.h"
#include "waveform/renderers/waveformwidgetrenderer.h"
#include "widget/wskincolor.h"

using namespace rendergraph;

namespace {

constexpr int kVerticesPerLine = 6; // 2 triangles

// A new vertex count makes the scene graph build its batches again. Beats
// enter and leave the view all the time, so keep some spare room.
int reservedVertexCount(int current, int needed) {
    constexpr int kStep = 8 * kVerticesPerLine;
    if (needed <= current && current <= 2 * needed + 2 * kStep) {
        return current;
    }
    return (needed + kStep - 1) / kStep * kStep;
}

// The spare vertices become empty triangles, which draw nothing
void clearSpareVertices(VertexUpdater* pUpdater, int vertexCount) {
    while (pUpdater->index() < vertexCount) {
        pUpdater->addRectangle({0.f, 0.f}, {0.f, 0.f});
    }
}

// An empty node must not be marked dirty again on every frame
void clearGeometry(GeometryNode* pNode) {
    if (pNode->geometry().vertexCount() != 0) {
        pNode->geometry().allocate(0);
        pNode->markDirtyGeometry();
    }
}

} // namespace

namespace allshader {

WaveformRenderBeat::WaveformRenderBeat(WaveformWidgetRenderer* waveformWidget,
        ::WaveformRendererAbstract::PositionSource type)
        : ::WaveformRendererAbstract(waveformWidget),
          m_isSlipRenderer(type == ::WaveformRendererAbstract::Slip) {
    initForRectangles<UniColorMaterial>(0);
    setUsePreprocess(true);

    // Child node drawn after (above) the normal beat lines: bar starts (red).
    auto pNode = std::make_unique<GeometryNode>();
    m_pDownbeatNode = pNode.get();
    m_pDownbeatNode->initForRectangles<UniColorMaterial>(0);
    appendChildNode(std::move(pNode));
}

void WaveformRenderBeat::setup(const QDomNode& node, const SkinContext& skinContext) {
    m_color = QColor(skinContext.selectString(node, QStringLiteral("BeatColor")));
    m_color = WSkinColor::getCorrectColor(m_color).toRgb();
}

void WaveformRenderBeat::draw(QPainter* painter, QPaintEvent* event) {
    Q_UNUSED(painter);
    Q_UNUSED(event);
    DEBUG_ASSERT(false);
}

void WaveformRenderBeat::preprocess() {
    if (!preprocessInner()) {
        clearGeometry(this);
        clearGeometry(m_pDownbeatNode);
    }
}

bool WaveformRenderBeat::preprocessInner() {
    const TrackPointer trackInfo = m_waveformRenderer->getTrackInfo();

    if (!trackInfo || (m_isSlipRenderer && !m_waveformRenderer->isSlipActive())) {
        return false;
    }

    auto positionType = m_isSlipRenderer ? ::WaveformRendererAbstract::Slip
                                         : ::WaveformRendererAbstract::Play;

    mixxx::BeatsPointer trackBeats = trackInfo->getBeats();
    if (!trackBeats) {
        return false;
    }

#ifndef __SCENEGRAPH__
    int alpha = m_waveformRenderer->getBeatGridAlpha();
    if (alpha == 0) {
        return false;
    }
    m_color.setAlphaF(alpha / 100.0f);
#endif

    if (!m_color.alpha()) {
        // Don't render the beatgrid lines is there are fully transparent
        return true;
    }

    const float devicePixelRatio = m_waveformRenderer->getDevicePixelRatio();

    const double trackSamples = m_waveformRenderer->getTrackSamples();
    if (trackSamples <= 0.0) {
        return false;
    }

    const double firstDisplayedPosition =
            m_waveformRenderer->getFirstDisplayedPosition(positionType);
    const double lastDisplayedPosition =
            m_waveformRenderer->getLastDisplayedPosition(positionType);

    const auto startPosition = mixxx::audio::FramePos::fromEngineSamplePos(
            firstDisplayedPosition * trackSamples);
    const auto endPosition = mixxx::audio::FramePos::fromEngineSamplePos(
            lastDisplayedPosition * trackSamples);

    if (!startPosition.isValid() || !endPosition.isValid()) {
        return false;
    }

    const float rendererBreadth = m_waveformRenderer->getBreadth();

    const float height = m_isSlipRenderer ? rendererBreadth / 2 : rendererBreadth;
    // Ticks: two short rectangles (at the top and at the bottom) for each beat
    // instead of one over the whole height
    const float tickHeight = std::min(m_tickHeight, height / 2);
    const bool ticks = tickHeight > 0.f;
    const int linesPerBeat = ticks ? 2 : 1;

    // Count the number of beats in the range to reserve space in the m_vertices vector.
    // Note that we could also use
    //   int numBearsInRange = trackBeats->numBeatsInRange(startPosition, endPosition);
    // for this, but there have been reports of that method failing with a DEBUG_ASSERT.
    // Bar start = every 4th beat counted from the first beat of the grid
    // (constant grids are anchored on a downbeat; for rekordbox imports the
    // anchor is the first PQTZ beat_number==1). Index is relative to the first
    // marker, computed once and then incremented.
    constexpr int kBeatsPerBar = 4;
    const auto firstIt = trackBeats->iteratorFrom(startPosition);
    int beatIndex = firstIt - trackBeats->cfirstmarker();

    int numBeatsInRange = 0;
    int numDownbeats = 0;
    {
        int idx = beatIndex;
        for (auto it = firstIt; it != trackBeats->cend() && *it <= endPosition; ++it, ++idx) {
            if (((idx % kBeatsPerBar) + kBeatsPerBar) % kBeatsPerBar == 0) {
                numDownbeats++;
            } else {
                numBeatsInRange++;
            }
        }
    }

    const int numBeatVertices = numBeatsInRange * kVerticesPerLine * linesPerBeat;
    const int numDownbeatVertices = numDownbeats * kVerticesPerLine * linesPerBeat;
    geometry().allocate(reservedVertexCount(geometry().vertexCount(), numBeatVertices));
    m_pDownbeatNode->geometry().allocate(reservedVertexCount(
            m_pDownbeatNode->geometry().vertexCount(), numDownbeatVertices));

    VertexUpdater vertexUpdater{geometry().vertexDataAs<Geometry::Point2D>()};
    VertexUpdater downbeatUpdater{
            m_pDownbeatNode->geometry().vertexDataAs<Geometry::Point2D>()};

    for (auto it = firstIt; it != trackBeats->cend() && *it <= endPosition; ++it, ++beatIndex) {
        double beatPosition = it->toEngineSamplePos();
        double xBeatPoint =
                m_waveformRenderer->transformSamplePositionInRendererWorld(
                        beatPosition, positionType);

        xBeatPoint = qRound(xBeatPoint * devicePixelRatio) / devicePixelRatio;

        const float x1 = static_cast<float>(xBeatPoint);
        if (((beatIndex % kBeatsPerBar) + kBeatsPerBar) % kBeatsPerBar == 0) {
            // thick (3 logical px), full height (or the ticks), opaque red
            if (ticks) {
                downbeatUpdater.addRectangle({x1 - 1.f, 0.f}, {x1 + 2.f, tickHeight});
                downbeatUpdater.addRectangle({x1 - 1.f, height - tickHeight}, {x1 + 2.f, height});
            } else {
                downbeatUpdater.addRectangle({x1 - 1.f, 0.f}, {x1 + 2.f, height});
            }
        } else if (ticks) {
            vertexUpdater.addRectangle({x1, 0.f}, {x1 + 1.f, tickHeight});
            vertexUpdater.addRectangle({x1, height - tickHeight}, {x1 + 1.f, height});
        } else {
            vertexUpdater.addRectangle({x1, 0.f}, {x1 + 1.f, height});
        }
    }
    DEBUG_ASSERT(numBeatVertices == vertexUpdater.index());
    DEBUG_ASSERT(numDownbeatVertices == downbeatUpdater.index());
    clearSpareVertices(&vertexUpdater, geometry().vertexCount());
    clearSpareVertices(&downbeatUpdater, m_pDownbeatNode->geometry().vertexCount());

    markDirtyGeometry();
    m_pDownbeatNode->markDirtyGeometry();
    m_pDownbeatNode->material().setUniform(1, m_downbeatColor);
    m_pDownbeatNode->markDirtyMaterial();

    material().setUniform(1, m_color);
    markDirtyMaterial();

    return true;
}

} // namespace allshader
