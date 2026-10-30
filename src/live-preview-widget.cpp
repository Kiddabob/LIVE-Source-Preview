#include "live-preview-widget.hpp"

#include <algorithm>
#include <cmath>

#include <QHideEvent>
#include <QPaintEngine>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QShowEvent>
#include <QSizePolicy>

#include <graphics/graphics.h>
#include <util/base.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace {
constexpr uint32_t kPreviewBackground = 0xFF111111;
}

LivePreviewWidget::LivePreviewWidget(obs_source_t *source, QWidget *parent) : QWidget(parent)
{
    source_ = obs_source_get_ref(source);

    if (source_) {
        const char *uuid = obs_source_get_uuid(source_);
        if (uuid)
            sourceUuid_ = QString::fromUtf8(uuid);

        // A live monitor must keep the source genuinely ACTIVE, not merely
        // "showing" in an auxiliary view.  This distinction matters for
        // nested Scene/Group sources: when their normal scene-item eye is
        // turned off, OBS removes the MAIN_VIEW activation and sources inside
        // the nested scene may otherwise stop producing frames.
        obs_source_inc_active(source_);
        activeReferenceHeld_ = true;
    }

    setObjectName(QStringLiteral("LiveSourcePreviewWidget"));
    setProperty("liveSourcePreview", true);
    setProperty("liveSourcePreviewUuid", sourceUuid_);
    setMinimumSize(96, 54);
    setMaximumSize(160, 90);
    resize(160, 90);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    // Match the native-window setup OBS itself uses for embedded displays.
    setAttribute(Qt::WA_PaintOnScreen, true);
    setAttribute(Qt::WA_StaticContents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_DontCreateNativeAncestors, true);
    setAttribute(Qt::WA_NativeWindow, true);
}

LivePreviewWidget::~LivePreviewWidget()
{
    destroyDisplay();

    if (source_ && activeReferenceHeld_) {
        obs_source_dec_active(source_);
        activeReferenceHeld_ = false;
    }

    if (source_) {
        obs_source_release(source_);
        source_ = nullptr;
    }
}

QPaintEngine *LivePreviewWidget::paintEngine() const
{
    return nullptr;
}

void LivePreviewWidget::paintEvent(QPaintEvent *event)
{
    // showEvent can run before the native child window is fully exposed.
    // paintEvent provides a reliable retry point, matching OBSQTDisplay.
    if (!display_)
        createDisplay();

    QWidget::paintEvent(event);
}

void LivePreviewWidget::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);

    if (!display_)
        createDisplay();
    else
        obs_display_set_enabled(display_, true);
}

void LivePreviewWidget::hideEvent(QHideEvent *event)
{
    if (display_)
        obs_display_set_enabled(display_, false);

    QWidget::hideEvent(event);
}

void LivePreviewWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    resizeDisplay();
}

void LivePreviewWidget::createDisplay()
{
#ifndef _WIN32
    blog(LOG_WARNING, "[Live Source Preview] Inline preview display is currently Windows-only.");
    return;
#else
    if (display_ || !source_ || !isVisible())
        return;

    // Calling winId() ensures the child HWND exists before creating the OBS swapchain.
    WId nativeId = winId();
    if (!nativeId)
        return;

    const qreal dpr = devicePixelRatioF();
    const uint32_t cx = std::max(1, qRound(width() * dpr));
    const uint32_t cy = std::max(1, qRound(height() * dpr));

    gs_init_data info = {};
    info.window.hwnd = reinterpret_cast<void *>(nativeId);
    info.cx = cx;
    info.cy = cy;
    info.num_backbuffers = 2;
    info.format = GS_BGRA;
    info.zsformat = GS_ZS_NONE;
    info.adapter = 0;

    display_ = obs_display_create(&info, kPreviewBackground);
    if (!display_) {
        blog(LOG_WARNING, "[Live Source Preview] Failed to create inline display for source '%s'.",
             obs_source_get_name(source_));
        return;
    }

    // The source activation lifetime is tied to the enabled preview widget,
    // not the swapchain.  That keeps nested scenes active even if this native
    // display is temporarily hidden/recreated by the Sources dock.
    obs_display_add_draw_callback(display_, &LivePreviewWidget::drawCallback, this);
#endif
}

void LivePreviewWidget::destroyDisplay()
{
    if (!display_)
        return;

    obs_display_remove_draw_callback(display_, &LivePreviewWidget::drawCallback, this);
    obs_display_destroy(display_);
    display_ = nullptr;
}

void LivePreviewWidget::resizeDisplay()
{
    if (!display_)
        return;

    const qreal dpr = devicePixelRatioF();
    const uint32_t cx = std::max(1, qRound(width() * dpr));
    const uint32_t cy = std::max(1, qRound(height() * dpr));
    obs_display_resize(display_, cx, cy);
}

void LivePreviewWidget::drawCallback(void *data, uint32_t cx, uint32_t cy)
{
    auto *self = static_cast<LivePreviewWidget *>(data);
    if (!self || !self->source_ || cx == 0 || cy == 0)
        return;

    const uint32_t sourceWidth = obs_source_get_width(self->source_);
    const uint32_t sourceHeight = obs_source_get_height(self->source_);
    if (sourceWidth == 0 || sourceHeight == 0)
        return;

    const float scaleX = static_cast<float>(cx) / static_cast<float>(sourceWidth);
    const float scaleY = static_cast<float>(cy) / static_cast<float>(sourceHeight);
    const float scale = std::min(scaleX, scaleY);

    const float renderedWidth = static_cast<float>(sourceWidth) * scale;
    const float renderedHeight = static_cast<float>(sourceHeight) * scale;
    const float x = (static_cast<float>(cx) - renderedWidth) * 0.5f;
    const float y = (static_cast<float>(cy) - renderedHeight) * 0.5f;

    gs_viewport_push();
    gs_projection_push();
    gs_matrix_push();

    gs_set_viewport(0, 0, static_cast<int>(cx), static_cast<int>(cy));
    gs_ortho(0.0f, static_cast<float>(cx), 0.0f, static_cast<float>(cy), -100.0f, 100.0f);
    gs_matrix_identity();
    gs_matrix_translate3f(x, y, 0.0f);
    gs_matrix_scale3f(scale, scale, 1.0f);

    // Render the OBS source directly.  The widget holds one MAIN_VIEW active
    // reference for its lifetime, so sources nested inside Scene/Group sources
    // remain active even when this source's normal scene-item eye is off.
    obs_source_video_render(self->source_);
    self->renderedFrames_.fetch_add(1, std::memory_order_relaxed);

    gs_matrix_pop();
    gs_projection_pop();
    gs_viewport_pop();
}
