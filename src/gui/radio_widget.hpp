// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Sarah Rose
#pragma once

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QRectF>
#include <QString>
#include <QWidget>
#include <memory>
#include <vector>

class QSvgRenderer;

class RadioWidget : public QWidget {
	Q_OBJECT
public:
	explicit RadioWidget(QWidget *parent = nullptr);
	~RadioWidget() override;

	void setFrame(const QImage &frame);
	// Scale the 240 x 320 LCD to the screen with area averaging instead of nearest
	// neighbour, which reads much better when the radio is drawn smaller than the LCD.
	void setSmoothing(bool on);
	bool smoothing() const { return smooth_; }
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	void keyChanged(const QString &name, bool pressed);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void keyReleaseEvent(QKeyEvent *event) override;

private:
	struct Button {
		QString name;
		QRectF rect;	// in the artwork's 380 x 880 coordinates
		double radius = 7;
	};

	void rebuild();
	const Button *hitTest(const QPointF &canvas) const;
	void releasePressed();
	void renderArtwork(const QSizeF &logical, double dpr);
	QString keyForEvent(QKeyEvent *event) const;

	QImage frame_;
	QImage scaled_;			// frame_ scaled to the screen's pixel size, when smoothing
	bool scaled_dirty_ = true;
	bool smooth_ = true;
	std::unique_ptr<QSvgRenderer> svg_;
	QPixmap art_;
	std::vector<Button> buttons_;
	QString pressed_;
	QPointF mouse_canvas_{-1, -1};
	bool has_mouse_ = false;
};
