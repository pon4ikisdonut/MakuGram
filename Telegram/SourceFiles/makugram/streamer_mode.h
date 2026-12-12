#pragma once

#include <optional>
#include <QtGui/QImage>
#include <QtGui/QPainter>

class QWidget;

namespace MakuGram {

[[nodiscard]] bool ObsRunning();

class StreamerTextLayer final {
public:
	StreamerTextLayer(QPainter &target, QSize size);
	StreamerTextLayer(QPainter &target, QRect bounds);
	~StreamerTextLayer();
	QPainter &painter();
	void finish();

private:
	QPainter &_target;
	QRect _bounds;
	QImage _image;
	std::optional<QPainter> _offscreen;
};

void SetStreamerBlur(QWidget *widget, bool enabled);
void DrawBlurredRound(QPainter &p, QRect rect, const QImage &frame);

} // namespace MakuGram
