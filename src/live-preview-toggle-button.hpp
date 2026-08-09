#pragma once

#include <QToolButton>

class QPaintEvent;

class LivePreviewToggleButton final : public QToolButton {
    Q_OBJECT

public:
    explicit LivePreviewToggleButton(QWidget *parent = nullptr);

    void syncTooltip();

protected:
    void paintEvent(QPaintEvent *event) override;
};
