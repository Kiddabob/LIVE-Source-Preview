#pragma once

#include <QWidget>
#include <QString>
#include <atomic>

#include <obs.h>

class QHideEvent;
class QPaintEngine;
class QPaintEvent;
class QResizeEvent;
class QShowEvent;

class LivePreviewWidget final : public QWidget {
    Q_OBJECT
    Q_PROPERTY(qulonglong liveSourcePreviewRenderedFrames READ renderedFrames)
    Q_PROPERTY(bool liveSourcePreviewDisplayReady READ displayReady)

public:
    explicit LivePreviewWidget(obs_source_t *source, QWidget *parent = nullptr);
    ~LivePreviewWidget() override;

    QString sourceUuid() const { return sourceUuid_; }
    qulonglong renderedFrames() const { return renderedFrames_.load(); }
    bool displayReady() const { return display_ != nullptr; }

protected:
    QPaintEngine *paintEngine() const override;
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    static void drawCallback(void *data, uint32_t cx, uint32_t cy);

    void createDisplay();
    void destroyDisplay();
    void resizeDisplay();

    obs_source_t *source_ = nullptr;
    obs_display_t *display_ = nullptr;
    QString sourceUuid_;
    bool activeReferenceHeld_ = false;
    std::atomic<qulonglong> renderedFrames_{0};
};
