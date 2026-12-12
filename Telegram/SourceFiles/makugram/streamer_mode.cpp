#include "makugram/streamer_mode.h"

#include "makugram/makugram_settings.h"
#include <QtGui/QPainterPath>
#include <QtWidgets/QGraphicsBlurEffect>
#include <QtWidgets/QWidget>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <tlhelp32.h>
#elif defined(Q_OS_MAC)
#include <libproc.h>
#include <vector>
#elif defined(Q_OS_LINUX)
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#endif

namespace MakuGram {

bool ObsRunning() {
#ifdef Q_OS_WIN
	const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE) return false;
	const auto close = gsl::finally([&] { CloseHandle(snapshot); });
	PROCESSENTRY32W entry = {};
	entry.dwSize = sizeof(entry);
	if (Process32FirstW(snapshot, &entry)) {
		do {
			const auto name = QString::fromWCharArray(entry.szExeFile);
			if (name.compare(u"obs64.exe"_q, Qt::CaseInsensitive) == 0
				|| name.compare(u"obs32.exe"_q, Qt::CaseInsensitive) == 0) {
				return true;
			}
		} while (Process32NextW(snapshot, &entry));
	}
#elif defined(Q_OS_MAC)
	const auto count = proc_listallpids(nullptr, 0);
	if (count <= 0) return false;
	auto pids = std::vector<pid_t>(count + 64);
	const auto used = proc_listallpids(pids.data(), pids.size() * sizeof(pid_t));
	for (auto i = 0; i < used && i < int(pids.size()); ++i) {
		char name[PROC_PIDPATHINFO_MAXSIZE] = {};
		if (proc_name(pids[i], name, sizeof(name)) > 0
			&& !qstricmp(name, "obs")) return true;
	}
#elif defined(Q_OS_LINUX)
	QDirIterator processes(u"/proc"_q, QDir::Dirs | QDir::NoDotAndDotDot);
	while (processes.hasNext()) {
		const auto path = processes.next();
		if (!processes.fileName().front().isDigit()) continue;
		QFile comm(path + u"/comm"_q);
		if (comm.open(QIODevice::ReadOnly) && comm.readLine(32).trimmed() == "obs") {
			return true;
		}
	}
#endif
	return false;
}

StreamerTextLayer::StreamerTextLayer(QPainter &target, QSize size)
: StreamerTextLayer(target, QRect(QPoint(), size)) {
}

StreamerTextLayer::StreamerTextLayer(QPainter &target, QRect bounds)
: _target(target)
, _bounds(bounds) {
	if (Settings::instance().streamerMode()) {
		_offscreen.emplace();
		_image = QImage(bounds.size(), QImage::Format_ARGB32_Premultiplied);
		_image.fill(Qt::transparent);
		if (!_image.isNull()) {
			_offscreen->begin(&_image);
			_offscreen->translate(-bounds.topLeft());
			_offscreen->setRenderHints(target.renderHints());
			_offscreen->setPen(target.pen());
			_offscreen->setFont(target.font());
		}
	}
}

StreamerTextLayer::~StreamerTextLayer() {
	finish();
}

QPainter &StreamerTextLayer::painter() {
	return _offscreen ? *_offscreen : _target;
}

void StreamerTextLayer::finish() {
	if (!_offscreen || !_offscreen->isActive()) return;
	_offscreen->end();
	const auto small = _image.scaled(
		std::max(1, _image.width() / 10),
		std::max(1, _image.height() / 8),
		Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
	_target.save();
	_target.setRenderHint(QPainter::SmoothPixmapTransform);
	_target.drawImage(_bounds, small);
	_target.restore();
}

void SetStreamerBlur(QWidget *widget, bool enabled) {
	if (enabled) {
		auto effect = new QGraphicsBlurEffect(widget);
		effect->setBlurRadius(widget->fontMetrics().height());
		widget->setGraphicsEffect(effect);
	} else {
		widget->setGraphicsEffect(nullptr);
	}
}

void DrawBlurredRound(QPainter &p, QRect rect, const QImage &frame) {
	if (frame.isNull()) return;
	const auto small = frame.scaled(5, 5, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
		.convertToFormat(QImage::Format_RGB32);
	QPainterPath circle;
	circle.addEllipse(QRectF(rect));
	p.save();
	p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
	p.setClipPath(circle, Qt::IntersectClip);
	p.drawImage(rect, small);
	p.restore();
}

} // namespace MakuGram
