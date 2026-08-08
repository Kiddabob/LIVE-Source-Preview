#pragma once

#include <QWidget>
#include <QString>

#include <obs.h>

class QHideEvent;
class QPaintEngine;
class QPaintEvent;
class QResizeEvent;
class QShowEvent;

class LivePreviewWidget final : public QWidget {
    Q_OBJECT

public:
    explicit LivePreviewWidget(obs_source_t *source, QWidget *parent = nullptr);
    ~LivePreviewWidget() override;

    QString sourceUuid() const { return sourceUuid_; }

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
};
