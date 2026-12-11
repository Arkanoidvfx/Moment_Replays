#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"
#include "core/winutil.h"

#include <windows.h>
#include <shobjidl.h>

#include <QDateTime>
#include <QDir>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QFile>
#include <QHash>
#include <QSettings>
#include <QFileIconProvider>
#include <QProcess>
#include <QRegularExpression>

namespace mr {

QString ago(double wall, const QLocale &locale)
{
	qint64 seconds = QDateTime::currentSecsSinceEpoch() - (qint64)wall;
	if (seconds < 60)
		return T("just now");
	if (seconds < 3600)
		return T("%1 min ago").arg(seconds / 60);
	QDateTime when = QDateTime::fromSecsSinceEpoch((qint64)wall);
	if (when.date() == QDate::currentDate() && seconds < 6 * 3600)
		return T("%1 h ago").arg(seconds / 3600);
	if (when.date() == QDate::currentDate())
		return T("Today, %1").arg(locale.toString(when.time(), QLocale::ShortFormat));
	if (when.date() == QDate::currentDate().addDays(-1))
		return T("Yesterday, %1").arg(locale.toString(when.time(), QLocale::ShortFormat));
	return locale.toString(when, QLocale::ShortFormat);
}

void show_in_folder(const QString &path)
{
	if (test_mode())
		return;
	QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(path)});
}

QString folder_problem_text(const FolderProblem &problem)
{
	if (problem.key == "folder_wrong_drive")
		return T("Wrong drive: OBS records to %1, so this folder must be on %1 too.").arg(qs(problem.drive));
	if (problem.key == "folder_not_found")
		return T("Not found. Connect the drive or choose another folder.");
	return T("Can't write to this folder. Choose another one.");
}

QString short_path(const QString &path, int max_chars)
{
	QString shown = QDir::toNativeSeparators(path);
	while (shown.endsWith('\\') && shown.size() > 3)
		shown.chop(1);
	// Too long for the line: the drive and the last folders stay, the middle goes.
	QStringList parts = shown.split('\\');
	while (shown.size() > max_chars && parts.size() > 3) {
		parts.removeAt(parts[1] == QString(QChar(0x2026)) ? 2 : 1);
		if (parts[1] != QString(QChar(0x2026)))
			parts.insert(1, QString(QChar(0x2026)));
		shown = parts.join('\\');
	}
	return shown;
}

QString path_html(const QString &path, const QString &game, const Look &look, int max_chars)
{
	QString shown = short_path(path, max_chars);
	QString html = QString("<span style=\"font-family:'Cascadia Mono',Consolas;font-size:12px;color:%1\">%2")
			       .arg(look.text2.name(), shown.toHtmlEscaped());
	if (!game.isEmpty())
		html += QString("\\<span style=\"color:%1;background:%2\">%3</span>\\")
				.arg(mix(look.accent_light, Qt::white, 0.3).name(), mix(look.card, look.accent, 0.22).name(), game.toHtmlEscaped());
	return html + "</span>";
}

namespace {
// Draws a path label again whenever its width changes, as long a path as fits.
class PathFit : public QObject {
public:
	using QObject::QObject;
	static void render(QLabel *label)
	{
		QString path = label->property("mrPath").toString(), game = label->property("mrGame").toString(),
			tail = label->property("mrTail").toString();
		QFont mono("Cascadia Mono");
		mono.setStyleHint(QFont::Monospace);
		mono.setPixelSize(12);
		double cell = QFontMetricsF(mono).horizontalAdvance('M');
		double room = label->width() - QFontMetricsF(label->font()).horizontalAdvance(tail) - 4;
		int max_chars = label->width() > 0 ? (int)(room / cell) - (game.isEmpty() ? 0 : (int)game.size() + 2) : 44;
		label->setText(path_html(path, game, look_of(label), std::max(8, max_chars)) + tail.toHtmlEscaped());
	}
	bool eventFilter(QObject *object, QEvent *event) override
	{
		if (event->type() == QEvent::Resize)
			render(static_cast<QLabel *>(object));
		return false;
	}
};
} // namespace

void show_path(QLabel *label, const QString &path, const QString &game, const QString &tail)
{
	if (!label->property("mrPathFit").toBool()) {
		label->setProperty("mrPathFit", true);
		label->setTextFormat(Qt::RichText);
		label->setWordWrap(false);
		label->setSizePolicy(QSizePolicy::Ignored, label->sizePolicy().verticalPolicy());
		label->installEventFilter(new PathFit(label));
	}
	label->setProperty("mrPath", path);
	label->setProperty("mrGame", game);
	label->setProperty("mrTail", tail);
	label->setToolTip(QDir::toNativeSeparators(path));
	PathFit::render(label);
}

// ---------------------------------------------------------------- key field

namespace {
QStringList caps_of(const std::string &text)
{
	QString first = qs(text).split(", ").value(0);
	return first.isEmpty() ? QStringList() : first.split(" + ");
}

QString cap_name(int key)
{
	switch (key) {
	case Qt::Key_Control:
		return "Ctrl";
	case Qt::Key_Shift:
		return "Shift";
	case Qt::Key_Alt:
		return "Alt";
	case Qt::Key_Meta:
		return "Win";
	}
	return {};
}
} // namespace

KeyField::KeyField(std::function<std::string()> text, std::function<void(const json &)> set, QWidget *parent)
	: QWidget(parent), read(std::move(text)), write(std::move(set))
{
	setFocusPolicy(Qt::StrongFocus);
	setCursor(Qt::PointingHandCursor);
	setAttribute(Qt::WA_Hover);
	setFixedHeight(40);
	setMinimumWidth(150);
	show_binding();
}

QSize KeyField::sizeHint() const
{
	QFontMetrics fm(mono_font(12));
	int w = 16;
	for (const QString &cap : caps)
		w += std::max(30, fm.horizontalAdvance(cap) + 20) + 5;
	return {std::max(150, w), 40};
}

void KeyField::show_binding()
{
	if (waiting)
		return;
	caps = caps_of(read());
	setAccessibleName(caps.isEmpty() ? T("No key") : caps.join(" + "));
	updateGeometry();
	update();
}

void KeyField::store(const json &bindings)
{
	write(bindings);
	stop_capture();
}

void KeyField::start_capture()
{
	waiting = true;
	held.clear();
	taken.clear();
	setFocus();
	if (loop)
		loop->stop();
	loop = new QVariantAnimation(this);
	loop->setStartValue(0.0);
	loop->setEndValue(1.0);
	loop->setDuration(1200);
	loop->setLoopCount(-1);
	connect(loop, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		pulse = v.toDouble();
		update();
	});
	loop->start(QAbstractAnimation::DeleteWhenStopped);
	update();
}

void KeyField::stop_capture()
{
	waiting = false;
	held.clear();
	if (loop)
		loop->stop();
	show_binding();
}

void KeyField::mousePressEvent(QMouseEvent *)
{
	if (!waiting)
		start_capture();
}

void KeyField::keyPressEvent(QKeyEvent *event)
{
	if (!waiting) {
		if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
			start_capture();
		else
			QWidget::keyPressEvent(event);
		return;
	}
	int key = event->key();
	if (QString mod = cap_name(key); !mod.isEmpty()) { // waiting for the key itself; show what is held
		if (!held.contains(mod))
			held << mod;
		update();
		return;
	}
	if (key == Qt::Key_Escape) {
		stop_capture();
		return;
	}
	if (key == Qt::Key_Backspace && event->modifiers() == Qt::NoModifier) { // clears the key
		store(json::array());
		return;
	}
	obs_key_t obs_key = obs_key_from_virtual_key((int)event->nativeVirtualKey());
	if (obs_key == OBS_KEY_NONE)
		return;
	json binding = {{"key", obs_key_to_name(obs_key)}};
	auto mods = event->modifiers();
	if (mods & Qt::ControlModifier)
		binding["control"] = true;
	if (mods & Qt::AltModifier)
		binding["alt"] = true;
	if (mods & Qt::ShiftModifier)
		binding["shift"] = true;
	if (mods & Qt::MetaModifier)
		binding["command"] = true;
	if (taken_by) {
		QString holder = taken_by(binding);
		if (!holder.isEmpty()) {
			taken = holder;
			shake(this);
			update();
			if (on_taken)
				on_taken(binding, holder);
			return;
		}
	}
	write(json::array({binding}));
	stop_capture();
}

void KeyField::keyReleaseEvent(QKeyEvent *event)
{
	if (QString mod = cap_name(event->key()); waiting && !mod.isEmpty()) {
		held.removeAll(mod);
		update();
	}
	QWidget::keyReleaseEvent(event);
}

void KeyField::focusOutEvent(QFocusEvent *event)
{
	if (waiting)
		stop_capture();
	QWidget::focusOutEvent(event);
}

void KeyField::enterEvent(QEnterEvent *)
{
	hover = true;
	update();
}

void KeyField::leaveEvent(QEvent *)
{
	hover = false;
	update();
}

void KeyField::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setOpacity(isEnabled() ? 1.0 : 0.45);
	QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
	const QColor blue("#5B7FEF");
	if (waiting) {
		QColor border = taken.isEmpty() ? mix(blue, mix(blue, Qt::white, 0.35), 0.5 - 0.5 * std::cos(pulse * 2 * M_PI)) : look.bad;
		painter.setPen(QPen(border, 2));
		painter.setBrush(look.field);
		painter.drawRoundedRect(r, 6, 6);
	} else if (caps.isEmpty()) {
		painter.setPen(QPen(hover ? mix(look.control, look.text, 0.2) : look.control, 1));
		painter.setBrush(hover ? mix(look.card, look.control, 0.5) : Qt::transparent);
		painter.drawRoundedRect(r, 6, 6);
	} else if (hover || shows_focus(this)) {
		painter.setPen(shows_focus(this) ? QPen(blue, 1) : Qt::NoPen);
		painter.setBrush(mix(look.card, look.control, 0.5));
		painter.drawRoundedRect(r, 6, 6);
	}

	QStringList shown = waiting ? held : caps;
	QString text;
	if (waiting && shown.isEmpty())
		text = taken.isEmpty() ? T("Press keys...") : T("Taken: %1").arg(taken);
	else if (!waiting && shown.isEmpty())
		text = T("+ Key");
	if (!text.isEmpty()) {
		painter.setFont(text_font(13));
		painter.setPen(waiting ? (taken.isEmpty() ? QColor("#A9BCF7") : look.bad) : (hover ? look.text2 : look.faint));
		painter.drawText(rect(), Qt::AlignCenter, painter.fontMetrics().elidedText(text, Qt::ElideRight, width() - 12));
		return;
	}
	// caps: 25 px on a 4 px side, 12.5 px semibold mono
	QFont font = mono_font(12);
	font.setPixelSize(13);
	font.setWeight(QFont::DemiBold);
	QFontMetrics fm(font);
	std::vector<int> widths;
	int total = 0;
	for (const QString &cap : shown) {
		widths.push_back(std::max(30, fm.horizontalAdvance(cap) + 18));
		total += widths.back() + 5;
	}
	total -= 5;
	double x = (width() - total) / 2.0, top = (height() - 29) / 2.0;
	painter.setFont(font);
	for (size_t i = 0; i < shown.size(); i++) {
		QRectF cap(x, top, widths[i], 25);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor("#121318"));
		painter.drawRoundedRect(cap.translated(0, 4), 6, 6);
		painter.setPen(QPen(QColor("#4A4F5C"), 1));
		painter.setBrush(QColor("#2E313B"));
		painter.drawRoundedRect(cap.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
		painter.setPen(QColor("#E6E8EE"));
		painter.drawText(cap, Qt::AlignCenter, shown[i]);
		x += widths[i] + 5;
	}
}

// ---------------------------------------------------------------- clip pictures

QString clip_length(double seconds)
{
	int total = std::max(0, (int)std::lround(seconds));
	if (total >= 3600)
		return QString("%1:%2:%3").arg(total / 3600).arg(total / 60 % 60, 2, 10, QChar('0')).arg(total % 60, 2, 10, QChar('0'));
	return QString("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QChar('0'));
}

Thumb::Thumb(QSize size, QWidget *parent) : QAbstractButton(parent), box(size)
{
	setFixedSize(size);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::TabFocus);
}

void Thumb::set(const QPixmap &p, double s)
{
	if (run) // a reveal still running ends where it was going
		return;
	picture = p;
	seconds = s;
	update();
}

void Thumb::reveal(const QPixmap &p, double s)
{
	if (run)
		run->stop();
	before = picture;
	picture = p;
	seconds = s;
	shown = 0;
	run = animate(this, 480, QEasingCurve::InOutCubic, [this](double t) {
		shown = t;
		update();
	}, [this] {
		shown = 1;
		before = {};
		update();
	});
}

void Thumb::paint_picture(QPainter &painter, const QPixmap &pixmap, const QRectF &r)
{
	QSizeF scaled = QSizeF(pixmap.size()).scaled(r.size(), Qt::KeepAspectRatioByExpanding);
	painter.drawPixmap(QRectF((r.width() - scaled.width()) / 2, (r.height() - scaled.height()) / 2, scaled.width(), scaled.height()),
			   pixmap, QRectF(pixmap.rect()));
}

void Thumb::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	QRectF r = QRectF(rect());
	QPainterPath clip;
	clip.addRoundedRect(r, 6, 6);
	painter.setClipPath(clip);
	painter.fillRect(r, QColor("#111214"));
	if (shown < 1) { // the old picture stays right of the edge that uncovers the new one
		if (!before.isNull())
			paint_picture(painter, before, r);
		QPainterPath uncovered;
		uncovered.addRect(QRectF(0, 0, r.width() * shown, r.height()));
		painter.setClipPath(clip.intersected(uncovered));
		painter.fillRect(r, QColor("#111214"));
	}
	if (!picture.isNull()) {
		paint_picture(painter, picture, r);
	} else {
		painter.setFont(icon_font(std::min(28, height() / 4)));
		painter.setPen(look.faint);
		painter.drawText(r, Qt::AlignCenter, QString(QChar(G_VIDEO)));
	}
	painter.setClipPath(clip);
	if (seconds > 0) {
		QFont font = text_font(11, 600);
		QFontMetrics fm(font);
		QString text = clip_length(seconds);
		QRectF badge(r.right() - fm.horizontalAdvance(text) - 14, r.bottom() - 22, fm.horizontalAdvance(text) + 8, 17);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(0, 0, 0, 190));
		painter.drawRoundedRect(badge, 3, 3);
		painter.setFont(font);
		painter.setPen(Qt::white);
		painter.drawText(badge, Qt::AlignCenter, text);
	}
	if (underMouse() || shows_focus(this)) {
		painter.setClipping(false);
		painter.setPen(QPen(shows_focus(this) ? look.accent_light : QColor(255, 255, 255, 60), shows_focus(this) ? 2 : 1));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
	}
}

MarksBar::MarksBar(QWidget *parent) : QWidget(parent)
{
	setFixedHeight(34);
}

void MarksBar::set(double s, std::vector<double> m)
{
	seconds = s;
	marks = std::move(m);
	update();
}

void MarksBar::pop()
{
	if (run)
		run->stop();
	popped = 0;
	run = animate(this, 300 + 60 * (int)std::min<size_t>(marks.size(), 6), QEasingCurve::Linear, [this](double t) {
		popped = t;
		update();
	});
}

void MarksBar::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	double y = 10;
	painter.fillRect(QRectF(0, y - 1, width(), 2), look.control);
	const QColor teal("#2FB39C");
	static const QEasingCurve overshoot(QEasingCurve::OutBack);
	size_t count = marks.size();
	for (size_t i = 0; i < count && seconds > 0; i++) {
		// each mark grows from nothing to a little over its size and settles, 60 ms after the one before it
		double span = popped >= 1 ? 1 : (popped * (300 + 60 * std::min<size_t>(count, 6)) - 60.0 * std::min<size_t>(i, 6)) / 300.0;
		double scale = overshoot.valueForProgress(std::clamp(span, 0.0, 1.0));
		if (scale <= 0)
			continue;
		double x = std::clamp(marks[i] / seconds, 0.0, 1.0) * (width() - 3) + 1.5;
		painter.setPen(Qt::NoPen);
		painter.setBrush(teal);
		painter.drawRoundedRect(QRectF(x - 1.5, y - 6 * scale, 3, 12 * scale), 1.5, 1.5);
	}
	painter.setFont(text_font(11));
	painter.setPen(look.muted);
	painter.drawText(QRectF(0, 18, 60, 16), Qt::AlignLeft | Qt::AlignVCenter, "0:00");
	painter.drawText(QRectF(width() - 60, 18, 60, 16), Qt::AlignRight | Qt::AlignVCenter, clip_length(seconds));
}

namespace {
constexpr int KEY_LINE = 28; // one line of text and keycaps, with the gap under it
QFont cap_font()
{
	QFont font = mono_font(12);
	font.setWeight(QFont::DemiBold);
	return font;
}
} // namespace

InlineKeys::InlineKeys(QWidget *parent) : QWidget(parent)
{
	QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	policy.setHeightForWidth(true);
	setSizePolicy(policy);
}

void InlineKeys::set(const QString &text, const QStringList &keys)
{
	pieces.clear();
	QFontMetricsF text_metrics(text_font(13)), cap_metrics(cap_font());
	static const QRegularExpression marker("%k(\\d)"), words("\\S+\\s*|\\s+");
	auto add_text = [&](const QString &part) {
		for (auto it = words.globalMatch(part); it.hasNext();) {
			QString word = it.next().captured();
			pieces.push_back({word, false, text_metrics.horizontalAdvance(word)});
		}
	};
	qsizetype at = 0;
	for (auto it = marker.globalMatch(text); it.hasNext();) {
		auto m = it.next();
		if (m.capturedStart() > at)
			add_text(text.mid(at, m.capturedStart() - at));
		for (const QString &cap : keys.value(m.captured(1).toInt()).split(" + ", Qt::SkipEmptyParts))
			pieces.push_back({cap, true, std::max(26.0, cap_metrics.horizontalAdvance(cap) + 14) + 4});
		at = m.capturedEnd();
	}
	if (at < text.size())
		add_text(text.mid(at));
	updateGeometry();
	update();
}

int InlineKeys::place(double width, std::vector<QPointF> *at) const
{
	double x = 0;
	int line = 0;
	for (size_t i = 0; i < pieces.size(); i++) {
		const Piece &piece = pieces[i];
		// never start a line with punctuation, nor split the keys of one combination
		bool glued = (!piece.cap && QString(",.;:!?)").contains(piece.text.left(1))) || (piece.cap && i > 0 && pieces[i - 1].cap);
		double trimmed = piece.cap ? piece.width - 4 : QFontMetricsF(text_font(13)).horizontalAdvance(piece.text.trimmed());
		if (piece.cap && !glued) // the first key of a combination goes down with the keys after it
			for (size_t j = i + 1; j < pieces.size() && pieces[j].cap; j++)
				trimmed += pieces[j].width;
		if (x > 0 && !glued && x + trimmed > width + 0.5) {
			x = 0;
			line++;
		}
		if (at)
			at->push_back(QPointF(x, line * KEY_LINE));
		x += piece.width;
	}
	return line + 1;
}

QSize InlineKeys::sizeHint() const
{
	double w = 0;
	for (auto &piece : pieces)
		w += piece.width;
	return {(int)std::ceil(w), 26};
}

QSize InlineKeys::minimumSizeHint() const
{
	double w = 0;
	for (auto &piece : pieces)
		w = std::max(w, piece.width);
	return {(int)std::ceil(w), 26};
}

int InlineKeys::heightForWidth(int width) const
{
	return place(width, nullptr) * KEY_LINE - 2;
}

bool InlineKeys::fits() const
{
	std::vector<QPointF> at;
	if (height() < place(width(), &at) * KEY_LINE - 2)
		return false;
	for (size_t i = 0; i < pieces.size(); i++) {
		const Piece &piece = pieces[i];
		double used = piece.cap ? piece.width - 4 : QFontMetricsF(text_font(13)).horizontalAdvance(piece.text.trimmed());
		if (at[i].x() + used > width() + 0.5)
			return false;
	}
	return true;
}

void InlineKeys::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	int needed = heightForWidth(width());
	if (minimumHeight() != needed)
		setMinimumHeight(needed);
}

void InlineKeys::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	QFont text = text_font(13), cap = cap_font();
	std::vector<QPointF> at;
	place(width(), &at);
	for (size_t i = 0; i < pieces.size(); i++) {
		const Piece &piece = pieces[i];
		double x = at[i].x(), y = at[i].y();
		if (!piece.cap) {
			painter.setFont(text);
			painter.setPen(look.text2);
			painter.drawText(QRectF(x, y, piece.width + 1, 22), Qt::AlignVCenter | Qt::AlignLeft, piece.text);
			continue;
		}
		double w = piece.width - 4;
		QRectF r(x + 2, y, w, 22);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor("#121318"));
		painter.drawRoundedRect(r.translated(0, 3), 5, 5);
		painter.setPen(QPen(QColor("#4A4F5C"), 1));
		painter.setBrush(QColor("#2E313B"));
		painter.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
		painter.setFont(cap);
		painter.setPen(QColor("#E6E8EE"));
		painter.drawText(r, Qt::AlignCenter, piece.text);
	}
}

// ---------------------------------------------------------------- scene picker

ScenePicker::ScenePicker(Plugin *plugin_, Names names_, const QString &value) : plugin(plugin_), names(names_)
{
	setEditable(true);
	setInsertPolicy(QComboBox::NoInsert);
	setEditText(value);
	load_names();
	connect(lineEdit(), &QLineEdit::textEdited, this, [this] { edited = true; });
}

void ScenePicker::select_name(const QString &value)
{
	int index = findText(value);
	if (index < 0) {
		insertItem(0, value);
		index = 0;
	}
	setCurrentIndex(index);
	if (currentText() != value)
		setEditText(value);
}

void ScenePicker::showPopup()
{
	if (!edited)
		load_names();
	QComboBox::showPopup();
}

void ScenePicker::load_names()
{
	const QString value = currentText();
	const QSignalBlocker block(this);
	clear();
	for (const auto &name : (plugin->*names)())
		addItem(qs(name));
	select_name(value);
}

// Explorer's thumbnail of a clip, for clips saved without a preview (older ones, or the picture was deleted).
QPixmap explorer_thumbnail(const QString &path, int width)
{
	static QHash<QString, QPixmap> cache;
	if (auto found = cache.find(path); found != cache.end())
		return *found;
	QPixmap picture;
	IShellItemImageFactory *factory = nullptr;
	if (SUCCEEDED(SHCreateItemFromParsingName((const wchar_t *)QDir::toNativeSeparators(path).utf16(), nullptr,
						  IID_PPV_ARGS(&factory)))) {
		HBITMAP bitmap = nullptr;
		if (SUCCEEDED(factory->GetImage({width, width * 9 / 16}, SIIGBF_THUMBNAILONLY, &bitmap)) && bitmap) {
			picture = QPixmap::fromImage(QImage::fromHBITMAP(bitmap));
			DeleteObject(bitmap);
		}
		factory->Release();
	}
	cache.insert(path, picture); // a failure is remembered too: Explorer is not asked again every refresh
	return picture;
}

// Steam keeps a game in <library>\steamapps\common\<installdir>; its appmanifest_<id>.acf names the folder, the
// id and the store name, and the Steam client keeps the store header in appcache\librarycache.
GameArt game_art(const QString &exe_path)
{
	static QHash<QString, GameArt> cache;
	QString key = exe_path.toLower();
	if (auto found = cache.find(key); found != cache.end())
		return *found;
	GameArt art;
	QString path = QDir::fromNativeSeparators(exe_path);
	int at = path.indexOf("/steamapps/common/", 0, Qt::CaseInsensitive);
	if (at > 0) {
		QString steamapps = path.left(at + 10);
		QString install = path.mid(at + 18).section('/', 0, 0);
		QDir apps(steamapps);
		for (const QString &file : apps.entryList({"appmanifest_*.acf"}, QDir::Files)) {
			QFile manifest(apps.filePath(file));
			if (!manifest.open(QIODevice::ReadOnly))
				continue;
			QString text = QString::fromUtf8(manifest.readAll());
			auto field = [&](const char *name) {
				QRegularExpressionMatch match =
					QRegularExpression(QString("\"%1\"\\s+\"([^\"]*)\"").arg(name), QRegularExpression::CaseInsensitiveOption)
						.match(text);
				return match.hasMatch() ? match.captured(1) : QString();
			};
			if (field("installdir").compare(install, Qt::CaseInsensitive) != 0)
				continue;
			art.name = field("name");
			QString id = field("appid");
			QSettings steam("HKEY_CURRENT_USER\\Software\\Valve\\Steam", QSettings::NativeFormat);
			QString root = steam.value("SteamPath").toString();
			for (const QString &picture : {QString("%1/appcache/librarycache/%2/library_header.jpg"),
						       QString("%1/appcache/librarycache/%2/header.jpg"),
						       QString("%1/appcache/librarycache/%2_header.jpg")}) {
				QPixmap header(picture.arg(root, id));
				if (!header.isNull()) {
					art.picture = header;
					art.header = true;
					break;
				}
			}
			break;
		}
	}
	if (art.picture.isNull())
		art.picture = QFileIconProvider().icon(QFileInfo(exe_path)).pixmap(32, 32);
	cache.insert(key, art);
	return art;
}

} // namespace mr
