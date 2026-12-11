#include "kit.h"

#include <QApplication>
#include <QAbstractTextDocumentLayout>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTimer>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QtMath>

namespace mr {

// ---------------------------------------------------------------- colours and glyphs

QColor mix(const QColor &a, const QColor &b, double t)
{
	return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
				float(a.blueF() + (b.blueF() - a.blueF()) * t), float(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
}

// On Yami (#1D1F26) the factors give the board's tokens: #272A33, #33363F, #3C404D, #1A1C22, #4A4F5C, #14151B.
Look look_of(const QWidget *widget)
{
	QPalette p = widget->palette();
	Look l;
	l.window = p.color(QPalette::Window);
	l.dark = l.window.lightness() < 128;
	l.text = p.color(QPalette::WindowText);
	l.accent = p.color(QPalette::Highlight);
	if (l.dark) {
		l.side = l.card = l.window.lighter(134);
		l.side_line = l.window.darker(141);
		l.card_line = l.window.lighter(166);
		l.row_line = l.window.lighter(168);
		l.control = l.window.lighter(203);
		l.control_hover = l.window.lighter(234);
		l.control_line = l.window.lighter(303);
		l.field = l.window.darker(112);
		l.field_line = l.window.lighter(242);
		l.accent_hover = l.accent.lighter(114);
		l.accent_light = mix(l.accent, Qt::white, 0.35);
		l.ok = QColor("#59D966");
		l.warn = QColor("#EABC48");
		l.bad = QColor("#E85E75");
		l.ok_fill = QColor("#183A24");
		l.ok_line = QColor("#2B7A43");
	} else {
		l.side = l.window.darker(104);
		l.card = mix(l.window, Qt::white, 0.6);
		l.side_line = l.window.darker(118);
		l.card_line = l.window.darker(112);
		l.row_line = l.window.darker(108);
		l.control = l.window.darker(110);
		l.control_hover = l.window.darker(118);
		l.control_line = l.window.darker(140);
		l.field = Qt::white;
		l.field_line = l.window.darker(135);
		l.accent_hover = l.accent.darker(112);
		l.accent_light = l.accent;
		l.ok = QColor("#1E8528");
		l.warn = QColor("#926E11");
		l.bad = QColor("#C01C37");
		l.ok_fill = QColor("#DDF3E0");
		l.ok_line = QColor("#7CC489");
	}
	l.text2 = mix(l.window, l.text, 0.80);
	l.muted = mix(l.window, l.text, 0.62);
	l.faint = mix(l.window, l.text, 0.50);
	l.warn_row = mix(l.card, l.warn, 0.05);
	return l;
}

QFont icon_font(int px)
{
	QFont font;
	font.setFamilies({"Segoe Fluent Icons", "Segoe MDL2 Assets"});
	font.setPixelSize(px);
	return font;
}

QFont text_font(int px, int weight)
{
	QFont font;
	font.setFamilies({"Segoe UI Variable Text", "Segoe UI"});
	font.setPixelSize(px);
	font.setWeight(QFont::Weight(weight));
	return font;
}

QFont mono_font(int px)
{
	QFont font;
	font.setFamilies({"Cascadia Mono", "Consolas"});
	font.setPixelSize(px);
	return font;
}

QIcon glyph_icon(ushort code, const QColor &color, int px)
{
	QPixmap pixmap(px * 2, px * 2);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setFont(icon_font(px * 2));
	painter.setPen(color);
	painter.drawText(pixmap.rect(), Qt::AlignCenter, QString(QChar(code)));
	painter.end();
	pixmap.setDevicePixelRatio(2);
	return QIcon(pixmap);
}

// The font goes through the style sheet: OBS's theme sets a font for every widget and would win over setFont().
QString glyph_style(const QColor &color, int px)
{
	return QString("font-family:'Segoe Fluent Icons','Segoe MDL2 Assets';font-size:%1px;color:%2;background:transparent")
		.arg(px)
		.arg(color.name());
}

QLabel *glyph_label(ushort code, const QColor &color, int px)
{
	auto *label = new QLabel(QString(QChar(code)));
	label->setFixedWidth(px + 2);
	label->setAlignment(Qt::AlignCenter);
	label->setStyleSheet(glyph_style(color, px));
	return label;
}

void set_glyph(QLabel *label, ushort code, const QColor &color, int px)
{
	label->setText(QString(QChar(code)));
	label->setStyleSheet(glyph_style(color, px));
}

QString qs(const std::string &text)
{
	return QString::fromStdString(text);
}

QString native(const std::string &path)
{
	return QString::fromStdString(path).replace('/', '\\');
}

QString soft(QString text)
{
	return text.replace(QChar('\\'), QString(QChar('\\')) + QChar(0x200B));
}

static QString logo_path; // :/moment-replays/Moment_Player_Logo.png (res/); its @2x twin sits beside it

void set_player_logo(const QString &one_x_path)
{
	logo_path = QDir::fromNativeSeparators(one_x_path);
}

QPixmap player_logo(qreal dpr)
{
	if (dpr > 1.01) {
		QPixmap sharp(QString(logo_path).replace(".png", "@2x.png"));
		if (!sharp.isNull()) {
			sharp.setDevicePixelRatio(2);
			return sharp;
		}
	}
	return QPixmap(logo_path);
}

QString with_player_logo(const QString &text)
{
	QString html = text.toHtmlEscaped();
	if (logo_path.isEmpty() || !QFileInfo::exists(logo_path))
		return html;
	// QTextDocument picks the @2x file itself on high-DPI screens; the no-break space keeps the logo with the name
	return html.replace("Moment Player", QString("<img src=\"%1\" width=\"16\" height=\"16\" style=\"vertical-align:middle\">"
						     "&nbsp;Moment&nbsp;Player")
						     .arg(logo_path.toHtmlEscaped()));
}

// The waving text of Moment Player's patch notes (moment_patch_notes.lua, WAVE), in Felix's colours.
void draw_wave_letter(QPainter &painter, const QWidget *widget, QPointF baseline, const QFont &font, QChar letter, int index)
{
	static QElapsedTimer clock; // one clock: every name on screen waves in step
	if (!clock.isValid())
		clock.start();
	const double t = clock.elapsed() / 1000.0;
	static const QColor dark_theme[] = {QColor("#2DB9A4"), QColor("#4FE2BF"), QColor("#C9FFEF")};
	static const QColor light_theme[] = {QColor("#0E6A76"), QColor("#0F8C88"), QColor("#2DB9A4")};
	const QColor *colors = look_of(widget).dark ? dark_theme : light_theme;
	double at = std::fmod(std::fmod(index * 0.022 - t * 0.28, 1.0) + 1.0, 1.0) * 3;
	int i = int(at);
	double u = at - i;
	u = u * u * (3 - 2 * u); // smoothstep, as the patch notes
	QColor color = mix(colors[i], colors[(i + 1) % 3], u);
	double px = font.pixelSize() > 0 ? font.pixelSize() : QFontInfo(font).pixelSize();
	double bob = std::sin(index * 0.42 - t * 0.5 * 2 * M_PI) * 1.275 * px / 16;
	painter.setFont(font);
	painter.setPen(color);
	painter.drawText(baseline + QPointF(0, bob), QString(letter));
}

namespace {
const QString player_name = "Moment Player"; // QTextDocument::find reads with_player_logo's no-break space as a space

QTimer *start_waving(QWidget *widget) // 30 repaints a second while it is on screen
{
	auto *ticker = new QTimer(widget);
	QObject::connect(ticker, &QTimer::timeout, widget, [widget] {
		if (widget->isVisible())
			widget->update();
	});
	ticker->start(33);
	return ticker;
}
} // namespace

// Lays the text out as QLabel does (its document: no margin, the label's font, width and alignment), paints it with
// the name left out, then paints the name letter by letter where the layout put it.
void PlayerLabel::paintEvent(QPaintEvent *event)
{
	if (textFormat() == Qt::PlainText || !text().contains("Moment&nbsp;Player")) {
		QLabel::paintEvent(event);
		return;
	}
	if (!ticker)
		ticker = start_waving(this);
	QRect cr = contentsRect().adjusted(margin(), margin(), -margin(), -margin());
	QTextDocument doc;
	doc.setDocumentMargin(0);
	doc.setDefaultFont(font());
	QTextOption option(alignment() & Qt::AlignHorizontal_Mask);
	option.setWrapMode(wordWrap() ? QTextOption::WordWrap : QTextOption::ManualWrap);
	doc.setDefaultTextOption(option);
	doc.setHtml(text());
	doc.setTextWidth(cr.width());
	std::vector<std::pair<int, int>> names; // document position, letters
	for (QTextCursor found = doc.find(player_name); !found.isNull(); found = doc.find(player_name, found)) {
		names.push_back({found.selectionStart(), int(player_name.size())});
		QTextCharFormat hidden;
		hidden.setForeground(Qt::transparent);
		found.mergeCharFormat(hidden);
	}
	const double height = doc.size().height();
	double top = cr.y();
	if (alignment() & Qt::AlignVCenter)
		top += std::max((cr.height() - height) / 2, 0.0);
	else if (alignment() & Qt::AlignBottom)
		top += std::max(cr.height() - height, 0.0);

	QPainter painter(this);
	painter.setRenderHint(QPainter::TextAntialiasing);
	painter.translate(cr.x(), top);
	QAbstractTextDocumentLayout::PaintContext context;
	context.palette = palette();
	context.palette.setColor(QPalette::Text, palette().color(foregroundRole()));
	doc.documentLayout()->draw(&painter, context);
	for (auto [start, count] : names)
		for (int k = 0; k < count; k++) {
			int at = start + k;
			QChar letter = doc.characterAt(at);
			if (letter.isSpace())
				continue;
			QTextBlock block = doc.findBlock(at);
			QTextLayout *layout = block.layout();
			QTextLine line = layout->lineForTextPosition(at - block.position());
			if (!line.isValid())
				continue;
			QTextCursor cursor(&doc);
			cursor.setPosition(at + 1); // the format of the letter before the cursor
			QPointF baseline = layout->position() + QPointF(line.cursorToX(at - block.position()), line.y() + line.ascent());
			draw_wave_letter(painter, this, baseline, cursor.charFormat().font(), letter, k);
		}
}

QVariantAnimation *animate(QObject *owner, int ms, QEasingCurve curve, std::function<void(double)> step, std::function<void()> done)
{
	auto *a = new QVariantAnimation(owner);
	a->setStartValue(0.0);
	a->setEndValue(1.0);
	a->setDuration(ms);
	a->setEasingCurve(curve);
	QObject::connect(a, &QVariantAnimation::valueChanged, owner, [step](const QVariant &v) { step(v.toDouble()); });
	if (done)
		QObject::connect(a, &QVariantAnimation::finished, owner, done);
	a->start(QAbstractAnimation::DeleteWhenStopped);
	return a;
}

// ---------------------------------------------------------------- cards and rows

Card::Card()
{
	setObjectName("mrCard");
	box = new QVBoxLayout(this);
	box->setContentsMargins(0, 0, 0, 0);
	box->setSpacing(0);
}

void Card::add(QWidget *row)
{
	if (box->count()) {
		auto *line = new QFrame();
		line->setObjectName("mrLine");
		line->setFixedHeight(1);
		box->addWidget(line);
	}
	box->addWidget(row);
}

void Card::clear()
{
	while (box->count()) {
		QLayoutItem *item = box->takeAt(0);
		if (item->widget())
			item->widget()->deleteLater();
		delete item;
	}
}

void Row::set_sub(const QString &text) const
{
	sub->setText(text);
	sub->setVisible(!text.isEmpty());
}

void Row::set_note(const QString &text, const QColor &color) const
{
	note->setText(text);
	note->setStyleSheet(QString("color:%1;font-size:12px").arg(color.name()));
	note->setVisible(!text.isEmpty());
}

Row make_row(const QString &title, const QString &sub, ushort icon, const QColor &icon_color)
{
	Row row;
	row.widget = new QWidget();
	row.widget->setObjectName("mrRow");
	row.line = new QHBoxLayout(row.widget);
	row.line->setContentsMargins(14, 9, 14, 9);
	row.line->setSpacing(12);
	if (icon) {
		row.icon = glyph_label(icon, icon_color.isValid() ? icon_color : look_of(row.widget).text2, 16);
		row.line->addWidget(row.icon, 0, Qt::AlignVCenter);
	}
	row.texts = new QVBoxLayout();
	row.texts->setSpacing(1);
	row.title = new QLabel(title);
	row.title->setObjectName("mrRowTitle");
	row.title->setWordWrap(true);
	row.sub = new PlayerLabel(sub);
	row.sub->setObjectName("mrSub");
	row.sub->setWordWrap(true);
	row.sub->setVisible(!sub.isEmpty());
	row.note = new QLabel();
	row.note->setWordWrap(true);
	row.note->setVisible(false);
	for (QLabel *label : {row.title, row.sub, row.note}) // never wider than the room the controls leave
		label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	row.texts->addWidget(row.title);
	row.texts->addWidget(row.sub);
	row.texts->addWidget(row.note);
	row.line->addLayout(row.texts, 1);
	row.controls = new QHBoxLayout();
	row.controls->setSpacing(8);
	row.line->addLayout(row.controls);
	row.widget->setMinimumHeight(52);
	return row;
}

QLabel *tag_label(const QString &text, bool player)
{
	auto *tag = new PlayerLabel(player ? with_player_logo(text) : text);
	if (player)
		tag->setTextFormat(Qt::RichText);
	tag->setObjectName("mrTag");
	tag->setProperty("player", player);
	return tag;
}

void add_tag(Row &row, const QString &text, bool player)
{
	int at = row.texts->indexOf(row.title);
	row.texts->removeWidget(row.title);
	row.title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
	row.title->setWordWrap(false);
	auto *line = new QHBoxLayout();
	line->setSpacing(6);
	line->addWidget(row.title);
	line->addWidget(tag_label(text, player));
	line->addStretch(1);
	row.texts->insertLayout(at, line);
}

QLabel *page_heading(const QString &text)
{
	auto *label = new QLabel(text);
	label->setObjectName("mrHeading");
	label->setContentsMargins(0, 12, 0, 0);
	return label;
}

QLabel *hint_label(const QString &text)
{
	auto *label = new PlayerLabel(text);
	label->setObjectName("mrSub");
	label->setWordWrap(true);
	label->setContentsMargins(2, 0, 2, 0);
	return label;
}

namespace {
// A scroll area sizes its page down to the page's minimum height, which squeezes rows below their natural size
// once the page is taller than the window. This keeps the page at the height its rows want for its width.
class NaturalHeight : public QObject {
public:
	using QObject::QObject;

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize) {
			auto *page = static_cast<QWidget *>(watched);
			QLayout *layout = page->layout();
			int height = layout->hasHeightForWidth() ? layout->totalHeightForWidth(page->width()) : layout->totalSizeHint().height();
			if (page->minimumHeight() != height)
				page->setMinimumHeight(height);
		}
		return false;
	}
};
} // namespace

QWidget *page_of(const QString &title, QVBoxLayout *&body, QWidget **inner_out)
{
	auto *inner = new QWidget();
	inner->installEventFilter(new NaturalHeight(inner));
	inner->setObjectName("mrPage");
	body = new QVBoxLayout(inner);
	body->setContentsMargins(24, 20, 24, 24);
	body->setSpacing(10);
	auto *label = new QLabel(title);
	label->setObjectName("mrTitle");
	body->addWidget(label);
	body->addSpacing(2);
	auto *scroll = new QScrollArea();
	scroll->setObjectName("mrScroll");
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setWidget(inner);
	if (inner_out)
		*inner_out = inner;
	return scroll;
}

// ---------------------------------------------------------------- switch

ToggleSwitch::ToggleSwitch(QWidget *parent) : QAbstractButton(parent)
{
	setCheckable(true);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::TabFocus);
	setFixedSize(40, 20);
	connect(this, &QAbstractButton::toggled, this, [this](bool on) {
		double from = pos, cfrom = colour;
		if (move)
			move->stop();
		if (fade)
			fade->stop();
		move = animate(this, 167, QEasingCurve::OutCubic, [this, from, on](double t) {
			pos = from + ((on ? 1.0 : 0.0) - from) * t;
			update();
		});
		fade = animate(this, 83, QEasingCurve::Linear, [this, cfrom, on](double t) {
			colour = cfrom + ((on ? 1.0 : 0.0) - cfrom) * t;
			update();
		});
	});
	connect(this, &QAbstractButton::pressed, this, [this] {
		if (press)
			press->stop();
		press = animate(this, 100, QEasingCurve::OutCubic, [this](double t) {
			stretch = t;
			update();
		});
	});
	connect(this, &QAbstractButton::released, this, [this] {
		if (press)
			press->stop();
		double from = stretch;
		press = animate(this, 120, QEasingCurve::OutCubic, [this, from](double t) {
			stretch = from * (1 - t);
			update();
		});
	});
}

void ToggleSwitch::set_checked_quietly(bool on)
{
	QSignalBlocker block(this);
	setChecked(on);
	pos = colour = on ? 1 : 0;
	update();
}

void ToggleSwitch::enterEvent(QEnterEvent *)
{
	hover = true;
	update();
}

void ToggleSwitch::leaveEvent(QEvent *)
{
	hover = false;
	update();
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
	if (!move && !fade)
		pos = colour = isChecked() ? 1 : 0;
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setOpacity(isEnabled() ? 1.0 : 0.45);
	QRectF track = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
	QColor off_fill = hover ? look.control_hover : look.control;
	QColor on_fill = hover ? look.accent_hover : look.accent;
	painter.setPen(QPen(mix(look.control_line, on_fill, colour), 1));
	painter.setBrush(mix(off_fill, on_fill, colour));
	painter.drawRoundedRect(track, 9.5, 9.5);
	// the thumb: 12 px, stretches to 17 px toward where it goes while pressed
	double w = 12 + 5 * stretch;
	double left = 4 + 20 * pos - (w - 12) * pos;
	painter.setPen(Qt::NoPen);
	painter.setBrush(mix(look.text2, Qt::white, colour));
	painter.drawRoundedRect(QRectF(left, 4, w, 12), 6, 6);
	if (shows_focus(this)) {
		painter.setPen(QPen(look.accent_light, 2));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(track.adjusted(-0.5, -0.5, 0.5, 0.5), 10, 10);
	}
}

// ---------------------------------------------------------------- button

Button::Button(const QString &text, ushort glyph_, Kind kind_, QWidget *parent) : QAbstractButton(parent), glyph(glyph_), kind(kind_)
{
	setText(text);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::TabFocus);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	auto dip_to = [this](double target, int ms) {
		if (dip)
			dip->stop();
		double from = scale;
		dip = animate(this, ms, QEasingCurve::OutCubic, [this, from, target](double t) {
			scale = from + (target - from) * t;
			update();
		});
	};
	connect(this, &QAbstractButton::pressed, this, [dip_to] { dip_to(0.97, 80); });
	connect(this, &QAbstractButton::released, this, [dip_to] { dip_to(1.0, 120); });
}

QSize Button::sizeHint() const
{
	QFontMetrics fm(text_font(kind == Link ? 12 : 13));
	if (kind == Icon)
		return {28, 28};
	int w = fm.horizontalAdvance(text()) + (kind == Link ? 0 : 24) + (logo ? 23 : glyph ? (text().isEmpty() ? 4 : 20) : 0);
	return {w, kind == Link ? fm.height() + 2 : 28};
}

void Button::set_glyph(ushort g)
{
	glyph = g;
	update();
}

void Button::set_kind(Kind k)
{
	kind = k;
	updateGeometry();
	update();
}

void Button::set_spinning(bool on)
{
	if (spin) {
		spin->stop();
		spin = nullptr;
	}
	angle = 0;
	if (on) {
		spin = new QVariantAnimation(this);
		spin->setStartValue(0.0);
		spin->setEndValue(360.0);
		spin->setDuration(900);
		spin->setLoopCount(-1);
		connect(spin, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			angle = v.toDouble();
			update();
		});
		spin->start(QAbstractAnimation::DeleteWhenStopped);
	}
	update();
}

void Button::enterEvent(QEnterEvent *)
{
	hover = true;
	update();
}

void Button::leaveEvent(QEvent *)
{
	hover = false;
	update();
}

void Button::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setOpacity(isEnabled() ? 1.0 : 0.45);
	QRectF r = QRectF(rect());
	painter.translate(r.center());
	painter.scale(scale, scale);
	painter.translate(-r.center());
	QColor fg = Qt::white;
	if (kind != Link) {
		QColor fill = kind == Primary ? (hover ? look.accent_hover : look.accent) : (hover ? look.control_hover : look.control);
		if (isChecked())
			fill = look.accent;
		if (!look.dark && kind != Primary && !isChecked())
			fg = look.text;
		painter.setPen(Qt::NoPen);
		painter.setBrush(fill);
		painter.drawRoundedRect(r, 4, 4);
	} else {
		fg = hover ? mix(look.accent_light, Qt::white, 0.25) : look.accent_light;
	}
	QFont font = text_font(kind == Link ? 12 : 13);
	if (kind == Link)
		font.setUnderline(true);
	QFontMetrics fm(font);
	int text_w = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
	int glyph_w = logo ? 16 : glyph ? 13 : 0;
	int gap = glyph_w && text_w ? 7 : 0;
	double x = kind == Icon || kind == Link ? (r.width() - glyph_w - gap - text_w) / 2 : 12;
	if (kind == Link)
		x = 0;
	if (logo) {
		painter.drawPixmap(QPointF(x, qRound((r.height() - 16) / 2)), player_logo(devicePixelRatioF()));
		x += glyph_w + gap;
	} else if (glyph) {
		QRectF g(x, 0, glyph_w, r.height());
		painter.save();
		if (angle != 0) {
			painter.translate(g.center());
			painter.rotate(angle);
			painter.translate(-g.center());
		}
		painter.setFont(icon_font(kind == Icon ? 12 : 13));
		painter.setPen(kind == Icon && look.dark ? look.text2 : fg);
		painter.drawText(g, Qt::AlignCenter, QString(QChar(glyph)));
		painter.restore();
		x += glyph_w + gap;
	}
	const QString name = "Moment Player";
	const int name_at = logo ? int(text().indexOf(name)) : -1;
	if (text_w && name_at < 0) {
		painter.setFont(font);
		painter.setPen(fg);
		painter.drawText(QRectF(x, 0, text_w + 2, r.height()), Qt::AlignVCenter | Qt::AlignLeft, text());
	} else if (text_w) { // the name waves, the words around it stay
		if (!ticker)
			ticker = start_waving(this);
		const double baseline = (r.height() - fm.height()) / 2.0 + fm.ascent();
		auto at = [&](int k) { return QPointF(x + fm.horizontalAdvance(text().left(k)), baseline); };
		painter.setFont(font);
		painter.setPen(fg);
		painter.drawText(at(0), text().left(name_at));
		painter.drawText(at(name_at + name.size()), text().mid(name_at + name.size()));
		for (int k = 0; k < name.size(); k++)
			if (!name[k].isSpace())
				draw_wave_letter(painter, this, at(name_at + k), font, name[k], k);
	}
	if (shows_focus(this)) {
		painter.setPen(QPen(look.accent_light, 2));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(r.adjusted(1, 1, -1, -1), 4, 4);
	}
}

// ---------------------------------------------------------------- pages column

namespace {
class NavButton : public QAbstractButton {
public:
	NavButton(ushort glyph, const QString &title, QWidget *parent) : QAbstractButton(parent), glyph(glyph)
	{
		setText(title);
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::TabFocus);
		setFixedHeight(36);
		setAccessibleName(title);
	}
	ushort glyph;
	bool hover = false;

protected:
	void enterEvent(QEnterEvent *) override
	{
		hover = true;
		update();
	}
	void leaveEvent(QEvent *) override
	{
		hover = false;
		update();
	}
	void paintEvent(QPaintEvent *) override
	{
		Look look = look_of(this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (hover && !isChecked()) {
			painter.setPen(Qt::NoPen);
			painter.setBrush(mix(look.side, look.text, 0.06));
			painter.drawRoundedRect(QRectF(rect()), 4, 4);
		}
		QColor fg = isChecked() ? QColor(Qt::white) : look.text2;
		if (!look.dark && !isChecked())
			fg = look.text;
		painter.setPen(fg);
		painter.setFont(icon_font(16));
		painter.drawText(QRectF(10, 0, 16, height()), Qt::AlignCenter, QString(QChar(glyph)));
		painter.setFont(text_font(13));
		painter.drawText(QRectF(36, 0, width() - 40, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
		if (shows_focus(this)) {
			painter.setPen(QPen(look.accent_light, 2));
			painter.setBrush(Qt::NoBrush);
			painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 4, 4);
		}
	}
};

class Fill : public QWidget {
public:
	using QWidget::QWidget;

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(look_of(this).accent);
		painter.drawRoundedRect(QRectF(rect()), 4, 4);
	}
};
} // namespace

NavList::NavList(QWidget *parent) : QWidget(parent)
{
	fill = new Fill(this);
	fill->setAttribute(Qt::WA_TransparentForMouseEvents);
	fill->lower();
}

void NavList::add(ushort glyph, const QString &title)
{
	auto *b = new NavButton(glyph, title, this);
	int i = (int)buttons.size();
	buttons.push_back(b);
	connect(b, &QAbstractButton::clicked, this, [this, i] {
		set_current(i, true);
		emit picked(i);
	});
	setFixedHeight((int)buttons.size() * 38 - 2);
	resizeEvent(nullptr);
}

void NavList::resizeEvent(QResizeEvent *)
{
	for (size_t i = 0; i < buttons.size(); i++)
		buttons[i]->setGeometry(0, (int)i * 38, width(), 36);
	if (!slide)
		place_fill(index * 38);
}

void NavList::place_fill(double y)
{
	fill->setGeometry(0, qRound(y), width(), 36);
	fill->lower();
}

void NavList::set_current(int i, bool animated)
{
	if (i < 0 || i >= (int)buttons.size())
		return;
	double from = fill->y(), to = i * 38;
	index = i;
	for (size_t k = 0; k < buttons.size(); k++)
		buttons[k]->setChecked((int)k == i);
	if (slide)
		slide->stop();
	if (!animated || from == to) {
		place_fill(to);
		return;
	}
	slide = animate(this, 220, QEasingCurve::OutCubic, [this, from, to](double t) { place_fill(from + (to - from) * t); });
}

// ---------------------------------------------------------------- saved pill

SavedPill::SavedPill(QWidget *parent) : QWidget(parent)
{
	setFixedHeight(26);
	setAttribute(Qt::WA_TransparentForMouseEvents);
}

QSize SavedPill::sizeHint() const
{
	return {150, 26};
}

QFont SavedPill::label_font(int weight) const
{
	QString label = property("label").toString();
	int px = 12;
	// the pill: 6 px in, the check 16, a 6 px gap, the text, 8 px out; sized with the bold (fresh) weight
	while (px > 10 && 36 + QFontMetrics(text_font(px, 600)).horizontalAdvance(label) > width())
		px--;
	return text_font(px, weight);
}

bool SavedPill::fits() const
{
	return 36 + QFontMetrics(label_font(600)).horizontalAdvance(property("label").toString()) <= width();
}

void SavedPill::pulse()
{
	if (run)
		run->stop();
	auto *a = new QVariantAnimation(this);
	a->setStartValue(0.0);
	a->setEndValue(1.6);
	a->setDuration(1600);
	connect(a, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
		t = v.toDouble();
		update();
	});
	run = a;
	a->start(QAbstractAnimation::DeleteWhenStopped);
}

void SavedPill::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	QString label = property("label").toString(); // set by the window, in its language
	QFont font = label_font(t < 1.3 ? 600 : 400);
	QFontMetrics fm(font);
	// line: 6 px in, check 12 px, 6 px gap, the text
	double x0 = 6, cy = height() / 2.0;
	double content_w = 16 + 6 + fm.horizontalAdvance(label);
	// how loud it is: 1 while the change is fresh, fading to 0 between 1.3 and 1.6 s
	double loud = t < 1.3 ? 1.0 : std::max(0.0, 1.0 - (t - 1.3) / 0.3);
	if (loud > 0) {
		double wipe = std::min(1.0, t / 0.22);
		wipe = 1 - std::pow(1 - wipe, 3);
		QRectF pill(0, cy - 11, x0 + content_w + 8, 22);
		painter.save();
		painter.setClipRect(QRectF(pill.left(), pill.top(), pill.width() * wipe, pill.height()));
		painter.setOpacity(loud);
		painter.setPen(QPen(look.ok_line, 1));
		painter.setBrush(look.ok_fill);
		painter.drawRoundedRect(pill.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
		painter.restore();
	}
	// the check: pops in a green disc (0.4 -> 1.25 -> 1 over 300 ms)
	QRectF check(x0, cy - 8, 16, 16);
	if (loud > 0) {
		double s = t < 0.19 ? 0.4 + 0.85 * (t / 0.19) : t < 0.3 ? 1.25 - 0.25 * ((t - 0.19) / 0.11) : 1.0;
		painter.save();
		painter.setOpacity(loud);
		painter.translate(check.center());
		painter.scale(s, s);
		painter.translate(-check.center());
		painter.setPen(Qt::NoPen);
		painter.setBrush(look.ok);
		painter.drawEllipse(check);
		painter.setFont(icon_font(10));
		painter.setPen(QColor("#14151B"));
		painter.drawText(check, Qt::AlignCenter, QString(QChar(G_OK)));
		painter.restore();
	}
	if (loud < 1) {
		painter.save();
		painter.setOpacity(1 - loud);
		painter.setFont(icon_font(12));
		painter.setPen(look.ok);
		painter.drawText(check, Qt::AlignCenter, QString(QChar(G_OK)));
		painter.restore();
	}
	painter.setFont(font);
	painter.setPen(mix(look.muted, look.dark ? QColor(Qt::white) : look.text, loud));
	painter.drawText(QRectF(x0 + 22, 0, width() - x0 - 22, height()), Qt::AlignVCenter | Qt::AlignLeft, label);
}

// ---------------------------------------------------------------- popups

Popup::Popup(QWidget *anchor_, bool upward_) : QFrame(anchor_->window(), Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
					      anchor(anchor_), upward(upward_)
{
	setObjectName("mrPopup");
	setAttribute(Qt::WA_DeleteOnClose);
	box = new QVBoxLayout(this);
	box->setContentsMargins(4, 4, 4, 4);
	box->setSpacing(0);
}

void Popup::open()
{
	adjustSize();
	QPoint below = anchor->mapToGlobal(QPoint(0, anchor->height() + 4));
	QPoint above = anchor->mapToGlobal(QPoint(0, -height() - 4));
	if (width() < anchor->width())
		resize(anchor->width(), height());
	home = upward ? above : below;
	QScreen *screen = anchor->screen();
	if (!upward && screen && home.y() + height() > screen->availableGeometry().bottom())
		home = above, upward = true;
	int dy = upward ? 4 : -4;
	move(home + QPoint(0, dy));
	setWindowOpacity(0);
	show();
	animate(this, 160, QEasingCurve::OutCubic, [this, dy](double t) {
		setWindowOpacity(t);
		move(home + QPoint(0, qRound(dy * (1 - t))));
	});
}

void Popup::close_animated()
{
	if (closing)
		return;
	closing = true;
	int dy = upward ? 4 : -4;
	animate(this, 100, QEasingCurve::InCubic, [this, dy](double t) {
		setWindowOpacity(1 - t);
		move(home + QPoint(0, qRound(dy * t)));
	}, [this] { close(); });
}

void Popup::hideEvent(QHideEvent *event)
{
	QFrame::hideEvent(event);
	if (closed) {
		auto call = closed;
		closed = nullptr;
		call();
	}
}

void Popup::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) {
		close_animated();
		return;
	}
	QFrame::keyPressEvent(event);
}

// ---------------------------------------------------------------- segmented, menu item

Segmented::Segmented(const QStringList &items, QWidget *parent) : QWidget(parent), labels(items)
{
	setFocusPolicy(Qt::TabFocus);
	setCursor(Qt::PointingHandCursor);
	setMouseTracking(true);
	setFixedHeight(30);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize Segmented::sizeHint() const
{
	QFontMetrics fm(text_font(13));
	int w = 6;
	for (const QString &label : labels)
		w += fm.horizontalAdvance(label) + 24;
	return {w, 30};
}

QRectF Segmented::part(int i) const
{
	QFontMetrics fm(text_font(13));
	double x0 = 3;
	for (int k = 0; k < i; k++)
		x0 += fm.horizontalAdvance(labels[k]) + 24;
	return QRectF(x0, 3, fm.horizontalAdvance(labels[i]) + 24, 24);
}

void Segmented::set_current(int i, bool animated)
{
	if (i < 0 || i >= count())
		return;
	double from = x < 0 ? part(i).x() : x, to = part(i).x();
	index = i;
	if (slide)
		slide->stop();
	if (!animated) {
		x = to;
		update();
		return;
	}
	slide = animate(this, 200, QEasingCurve::OutCubic, [this, from, to](double t) {
		x = from + (to - from) * t;
		update();
	});
}

void Segmented::click(int i)
{
	if (i == index || i < 0 || i >= count())
		return;
	set_current(i, true);
	emit picked(i);
}

void Segmented::mousePressEvent(QMouseEvent *event)
{
	for (int i = 0; i < count(); i++)
		if (part(i).contains(event->position()))
			click(i);
}

void Segmented::mouseMoveEvent(QMouseEvent *event)
{
	int was = hover;
	hover = -1;
	for (int i = 0; i < count(); i++)
		if (part(i).contains(event->position()))
			hover = i;
	if (hover != was)
		update();
}

void Segmented::leaveEvent(QEvent *)
{
	hover = -1;
	update();
}

void Segmented::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Left)
		click(index - 1);
	else if (event->key() == Qt::Key_Right)
		click(index + 1);
	else
		QWidget::keyPressEvent(event);
}

void Segmented::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setOpacity(isEnabled() ? 1.0 : 0.45);
	painter.setPen(QPen(hasFocus() ? look.accent_light : look.field_line, 1));
	painter.setBrush(look.field);
	painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
	if (x < 0)
		x = part(index).x();
	QRectF on = part(index);
	on.moveLeft(x);
	painter.setPen(Qt::NoPen);
	painter.setBrush(look.control);
	painter.drawRoundedRect(on, 3, 3);
	painter.setFont(text_font(13));
	for (int i = 0; i < count(); i++) {
		painter.setPen(i == index ? (look.dark ? QColor(Qt::white) : look.text) : i == hover ? look.text : look.text2);
		painter.drawText(part(i), Qt::AlignCenter, labels[i]);
	}
}

MenuItem::MenuItem(const QString &title, const QString &sub_, QWidget *parent) : QAbstractButton(parent), sub(sub_)
{
	setText(title);
	setCursor(Qt::PointingHandCursor);
	setFocusPolicy(Qt::StrongFocus);
}

QSize MenuItem::sizeHint() const
{
	QFontMetrics fm(text_font(13));
	int lead = !picture.isNull() ? 30 : glyph ? 26 : 0;
	return {8 + lead + std::max(fm.horizontalAdvance(text()), QFontMetrics(text_font(11)).horizontalAdvance(sub)) + 36,
		sub.isEmpty() ? 30 : 44};
}

void MenuItem::enterEvent(QEnterEvent *)
{
	hover = true;
	update();
}

void MenuItem::leaveEvent(QEvent *)
{
	hover = false;
	update();
}

void MenuItem::paintEvent(QPaintEvent *)
{
	Look look = look_of(this);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setOpacity(isEnabled() ? 1.0 : 0.5);
	if (hover || shows_focus(this)) {
		painter.setPen(Qt::NoPen);
		painter.setBrush(look.control);
		painter.drawRoundedRect(QRectF(rect()), 4, 4);
	}
	double x = 8;
	if (!picture.isNull()) {
		QRectF pic(x, (height() - 10) / 2.0, 20, 10);
		painter.drawPixmap(pic.toRect(), picture);
		x += 30;
	} else if (glyph) {
		painter.setFont(icon_font(14));
		painter.setPen(look.text2);
		painter.drawText(QRectF(x, 0, 16, height()), Qt::AlignCenter, QString(QChar(glyph)));
		x += 26;
	}
	QFont title = text_font(13, current ? 600 : 400);
	painter.setFont(title);
	painter.setPen(look.text);
	if (sub.isEmpty()) {
		painter.drawText(QRectF(x, 0, width() - x - 28, height()), Qt::AlignVCenter | Qt::AlignLeft, text());
	} else {
		painter.drawText(QRectF(x, 5, width() - x - 28, 18), Qt::AlignVCenter | Qt::AlignLeft, text());
		painter.setFont(text_font(11));
		painter.setPen(look.muted);
		painter.drawText(QRectF(x, 23, width() - x - 28, 16), Qt::AlignVCenter | Qt::AlignLeft, sub);
	}
	if (current) {
		painter.setFont(icon_font(12));
		painter.setPen(look.text);
		painter.drawText(QRectF(width() - 26, 0, 18, height()), Qt::AlignCenter, QString(QChar(G_OK)));
	}
}

// ---------------------------------------------------------------- page change, shake, fold

void PageStack::show_page(int index, bool animated)
{
	int before = currentIndex();
	setCurrentIndex(index);
	QWidget *page = currentWidget();
	if (!animated || before == index || !page)
		return;
	if (auto *scroll = qobject_cast<QScrollArea *>(page))
		scroll->verticalScrollBar()->setValue(0);
	int dir = index > before ? 1 : -1;
	auto *effect = new QGraphicsOpacityEffect(page);
	effect->setOpacity(0);
	page->setGraphicsEffect(effect);
	QPointer<QWidget> guard(page);
	animate(page, 240, QEasingCurve::OutCubic, [guard, effect, dir](double t) {
		if (!guard)
			return;
		effect->setOpacity(t);
		guard->move(0, qRound(12 * dir * (1 - t)));
	}, [guard] {
		if (!guard)
			return;
		guard->setGraphicsEffect(nullptr);
		guard->move(0, 0);
	});
}

void shake(QWidget *widget)
{
	if (widget->property("mrShaking").toBool())
		return;
	widget->setProperty("mrShaking", true);
	QPointer<QWidget> guard(widget);
	QPoint home = widget->pos();
	animate(widget, 300, QEasingCurve::Linear, [guard, home](double t) {
		if (guard)
			guard->move(home + QPoint(qRound(std::sin(t * M_PI * 6) * 5 * (1 - t)), 0));
	}, [guard, home] {
		if (!guard)
			return;
		guard->move(home);
		guard->setProperty("mrShaking", false);
	});
}

FlowLayout::~FlowLayout()
{
	while (QLayoutItem *item = takeAt(0))
		delete item;
}

QLayoutItem *FlowLayout::takeAt(int i)
{
	if (i < 0 || i >= count())
		return nullptr;
	QLayoutItem *item = items[i];
	items.erase(items.begin() + i);
	return item;
}

void FlowLayout::setGeometry(const QRect &rect)
{
	QLayout::setGeometry(rect);
	arrange(rect, true);
}

QSize FlowLayout::minimumSize() const
{
	QSize size;
	for (QLayoutItem *item : items)
		size = size.expandedTo(item->minimumSize());
	QMargins m = contentsMargins();
	return size + QSize(m.left() + m.right(), m.top() + m.bottom());
}

int FlowLayout::arrange(const QRect &rect, bool apply) const
{
	QMargins m = contentsMargins();
	QRect area = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
	int x = area.x(), y = area.y(), line = 0;
	std::vector<std::pair<QLayoutItem *, QPoint>> row; // the current line, placed once its height is known
	auto finish = [&] {
		for (auto &[item, at] : row) // each item centred in its line
			if (apply)
				item->setGeometry(QRect(at + QPoint(0, (line - item->sizeHint().height()) / 2), item->sizeHint()));
		row.clear();
	};
	for (QLayoutItem *item : items) {
		if (item->isEmpty())
			continue;
		QSize size = item->sizeHint();
		if (x > area.x() && x + size.width() > area.right() + 1) {
			finish();
			x = area.x();
			y += line + gap;
			line = 0;
		}
		row.push_back({item, QPoint(x, y)});
		x += size.width() + gap;
		line = std::max(line, size.height());
	}
	finish();
	return y + line - rect.y() + m.bottom();
}

namespace {
// Paints the old and the new look of a widget while it rolls; the widget itself is hidden under it meanwhile.
class RollCover : public QWidget {
public:
	RollCover(QWidget *over, QPixmap before_, QPixmap after_, int dir_)
		: QWidget(over->parentWidget()), before(std::move(before_)), after(std::move(after_)), dir(dir_)
	{
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setGeometry(over->geometry());
		show();
		raise();
	}
	double t = 0;

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		double travel = height() * 0.7;
		painter.setOpacity(1 - t);
		painter.drawPixmap(QPointF(0, dir * travel * t), before);
		painter.setOpacity(t);
		painter.drawPixmap(QPointF(0, -dir * travel * (1 - t)), after);
	}

private:
	QPixmap before, after;
	int dir;
};
} // namespace

void roll(QWidget *widget, int dir, const std::function<void()> &change)
{
	if (!widget->isVisible() || widget->graphicsEffect() || !widget->parentWidget()) { // hidden, or still rolling
		change();
		return;
	}
	QPixmap before = widget->grab();
	change();
	if (QLayout *layout = widget->parentWidget()->layout())
		layout->activate(); // the new text's size, before its picture is taken
	QPixmap after = widget->grab();
	if (before.toImage() == after.toImage())
		return;
	auto *hide = new QGraphicsOpacityEffect(widget);
	hide->setOpacity(0);
	widget->setGraphicsEffect(hide);
	auto *cover = new RollCover(widget, std::move(before), std::move(after), dir);
	QPointer<QWidget> guard(widget);
	animate(cover, 160, QEasingCurve::OutCubic, [cover](double t) {
		cover->t = t;
		cover->update();
	}, [cover, guard] {
		if (guard)
			guard->setGraphicsEffect(nullptr);
		cover->deleteLater();
	});
}

void roll_text(QLabel *label, const QString &text)
{
	if (label->text() != text)
		roll(label, 1, [label, text] { label->setText(text); });
}

void unfold(QWidget *widget, bool open, std::function<void()> done)
{
	QPointer<QWidget> guard(widget);
	auto *effect = new QGraphicsOpacityEffect(widget);
	widget->setGraphicsEffect(effect);
	if (open) {
		widget->setMaximumHeight(0);
		widget->show();
		int full = widget->sizeHint().height();
		effect->setOpacity(0);
		animate(widget, 220, QEasingCurve::OutExpo, [guard, effect, full](double t) {
			if (!guard)
				return;
			guard->setMaximumHeight(qRound(full * t));
			effect->setOpacity(t);
		}, [guard, done] {
			if (!guard)
				return;
			guard->setMaximumHeight(QWIDGETSIZE_MAX);
			guard->setGraphicsEffect(nullptr);
			if (done)
				done();
		});
	} else {
		int full = widget->height();
		animate(widget, 160, QEasingCurve::InCubic, [guard, effect, full](double t) {
			if (!guard)
				return;
			guard->setMaximumHeight(qRound(full * (1 - t)));
			effect->setOpacity(1 - t);
		}, [guard, done] {
			if (!guard)
				return;
			guard->hide();
			guard->setMaximumHeight(QWIDGETSIZE_MAX);
			guard->setGraphicsEffect(nullptr);
			if (done)
				done();
		});
	}
}

} // namespace mr
