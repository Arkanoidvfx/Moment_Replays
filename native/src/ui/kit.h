// The settings window's building blocks: colours, glyphs, cards and rows, and the custom-drawn controls of
// window B (switch, buttons, sidebar, saved pill, popups, page change). Colours follow OBS's palette, so the window
// matches whatever theme OBS uses; on Yami they are the board's tokens (docs/WINDOW_B.md).
#pragma once
#include <QAbstractButton>
#include <QFrame>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPointer>
#include <QStackedWidget>
#include <QVariantAnimation>
#include <QWidget>

#include <functional>
#include <vector>

class QHBoxLayout;
class QVBoxLayout;
class QGraphicsOpacityEffect;
class QPainter;
class QTimer;

namespace mr {

// Segoe Fluent Icons (Windows 11) / Segoe MDL2 Assets (Windows 10): the same code points.
enum Glyph : ushort {
	G_HOME = 0xE80F, G_FOLDER = 0xE8B7, G_NAMING = 0xE8AC, G_KEYBOARD = 0xE765, G_SOUND = 0xE767, G_GAME = 0xE7FC,
	G_SYNC = 0xE895, G_RECORD = 0xE7C8, G_VIDEO = 0xE714, G_WARNING = 0xE7BA, G_ERROR = 0xE783, G_OK = 0xE73E,
	G_PLAY = 0xE768, G_OPEN_FOLDER = 0xE838, G_CLOSE = 0xE8BB, G_ADD = 0xE710, G_INFO = 0xE946, G_CUT = 0xE8C6,
	G_FLAG = 0xE7C1, G_SAVE = 0xE74E, G_DOWNLOAD = 0xE896, G_MOVE = 0xE8DE, G_FORWARD = 0xE72A, G_DOWN = 0xE70D,
	G_UP = 0xE70E, G_SETTINGS = 0xE713, G_MONITOR = 0xE7F4, G_LINK = 0xE71B, G_EXTERNAL = 0xE8A7, G_GLOBE = 0xE774,
	G_DELETE = 0xE74D, G_EDIT = 0xE70F, G_LOCK = 0xE72E, G_MORE = 0xE712, G_PAGE = 0xE7C3, G_CLOCK = 0xE823,
	G_BLOCK = 0xE733, G_IMPORT = 0xE8B5, G_EXPORT = 0xEDE1, G_POWER = 0xE7E8, G_STOP = 0xE71A, G_BLANK = 0x0020,
	G_RADIO = 0xECCB, G_FOLDER_MOVE = 0xE8DE, G_ARROW_RIGHT = 0xE72A, G_SEARCH = 0xE721, G_CHECK_BOX = 0xE739,
};

struct Look {
	bool dark = true;
	QColor window, side, side_line, card, card_line, row_line, warn_row;
	QColor control, control_hover, control_line, field, field_line;
	QColor text, text2, muted, faint;
	QColor accent, accent_hover, accent_light, ok, warn, bad, ok_fill, ok_line;
};
Look look_of(const QWidget *widget);
QColor mix(const QColor &a, const QColor &b, double t); // t = 0: a, 1: b

QFont icon_font(int px);
QFont text_font(int px, int weight = 400);
QFont mono_font(int px = 12);
QIcon glyph_icon(ushort code, const QColor &color, int px = 16);
QString glyph_style(const QColor &color, int px);
QLabel *glyph_label(ushort code, const QColor &color, int px = 16);
void set_glyph(QLabel *label, ushort code, const QColor &color, int px = 16);
QString qs(const std::string &text);
QString native(const std::string &path); // as Windows shows it
QString soft(QString text);              // lets a long path wrap after each backslash

// The Moment Player logo (res/Moment_Player_Logo.png in the DLL, 16 px, and @2x) goes before every mention of Moment Player,
// so it is clear what works only there.
void set_player_logo(const QString &one_x_path);
QPixmap player_logo(qreal dpr);             // 16 px logical
QString with_player_logo(const QString &text); // escaped rich text, the logo before each "Moment Player"
// One letter of the waving name, like the patch notes in Moment Player: letter `index` bobs and takes Felix's colours,
// which run through the name over time.
void draw_wave_letter(QPainter &painter, const QWidget *widget, QPointF baseline, const QFont &font, QChar letter, int index);

// A label whose text names Moment Player (with_player_logo): the name waves in Felix's colours. QLabel still sizes
// and wraps it; without the name it is a plain QLabel.
class PlayerLabel : public QLabel {
public:
	using QLabel::QLabel;

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	QTimer *ticker = nullptr;
};

// Runs `step(t)` for t from 0 to 1 over `ms`, eased, then `done`. Stops when `owner` goes away.
QVariantAnimation *animate(QObject *owner, int ms, QEasingCurve curve, std::function<void(double)> step,
			   std::function<void()> done = {});

// ---------------------------------------------------------------- cards and rows

class Card : public QFrame {
public:
	Card();
	void add(QWidget *row); // a 1 px line between rows
	void clear();
	QVBoxLayout *box;
};

// One line of a card: icon, a title with a muted line under it, controls on the right. Every row has an icon.
// A focus ring only after the keyboard moved focus (Tab), never after a click or when the window opens.
inline bool shows_focus(const QWidget *widget)
{
	return widget->hasFocus() && widget->window()->testAttribute(Qt::WA_KeyboardFocusChange);
}

struct Row {
	QWidget *widget = nullptr;
	QLabel *icon = nullptr, *title = nullptr, *sub = nullptr, *note = nullptr;
	QVBoxLayout *texts = nullptr;
	QHBoxLayout *controls = nullptr;
	QHBoxLayout *line = nullptr;
	void set_sub(const QString &text) const;
	void set_note(const QString &text, const QColor &color) const;
};
Row make_row(const QString &title, const QString &sub, ushort icon, const QColor &icon_color = {});
void add_tag(Row &row, const QString &tag, bool player = false); // "Save replay [OBS]"
// A small tag after a title; `player` (blue) marks what works only in Moment Player.
QLabel *tag_label(const QString &text, bool player = false);

QLabel *page_heading(const QString &text);  // "Latest clip", left-aligned
QLabel *hint_label(const QString &text);    // a muted 12 px line under a card
QWidget *page_of(const QString &title, QVBoxLayout *&body, QWidget **inner_out = nullptr);

// ---------------------------------------------------------------- controls

class ToggleSwitch : public QAbstractButton {
	Q_OBJECT
public:
	explicit ToggleSwitch(QWidget *parent = nullptr);
	QSize sizeHint() const override { return {40, 20}; }
	void set_checked_quietly(bool on); // no signal, no animation

protected:
	void paintEvent(QPaintEvent *) override;
	void enterEvent(QEnterEvent *) override;
	void leaveEvent(QEvent *) override;

private:
	double pos = 0, colour = 0, stretch = 0; // 0 off .. 1 on; pressed thumb grows to 17 px
	bool hover = false;
	QPointer<QVariantAnimation> move, fade, press;
};

// A button drawn the board's way: control or accent fill, optional glyph, dips to 97 % while pressed.
class Button : public QAbstractButton {
	Q_OBJECT
public:
	enum Kind { Normal, Primary, Icon, Link };
	Button(const QString &text, ushort glyph = 0, Kind kind = Normal, QWidget *parent = nullptr);
	QSize sizeHint() const override;
	void set_glyph(ushort glyph);
	void set_kind(Kind kind);
	void set_spinning(bool on); // the glyph turns (Check now, Saving...)
	bool logo = false;          // the Moment Player logo in place of the glyph, and the name waving

protected:
	void paintEvent(QPaintEvent *) override;
	void enterEvent(QEnterEvent *) override;
	void leaveEvent(QEvent *) override;

private:
	ushort glyph;
	Kind kind;
	bool hover = false;
	double scale = 1, angle = 0;
	QPointer<QVariantAnimation> dip, spin;
	QTimer *ticker = nullptr; // the waving name
};

// The pages column: one blue fill behind the list that slides to the picked page.
class NavList : public QWidget {
	Q_OBJECT
public:
	explicit NavList(QWidget *parent = nullptr);
	void add(ushort glyph, const QString &title);
	void set_current(int index, bool animated);
	int current() const { return index; }
	QAbstractButton *button(int i) const { return buttons[i]; }
	int count() const { return (int)buttons.size(); }

signals:
	void picked(int index);

protected:
	void resizeEvent(QResizeEvent *) override;

private:
	std::vector<QAbstractButton *> buttons;
	QWidget *fill;
	int index = 0;
	QPointer<QVariantAnimation> slide;
	void place_fill(double y);
};

// "All changes saved" under the pages: on each change a green pill wipes in, the check pops, then it settles.
class SavedPill : public QWidget {
public:
	explicit SavedPill(QWidget *parent = nullptr);
	QSize sizeHint() const override;
	void pulse();
	bool fits() const; // the label fits at 10 px or more

protected:
	void paintEvent(QPaintEvent *) override;

private:
	QFont label_font(int weight) const; // 12 px, smaller (down to 10) when the label is too long for the width
	double t = 1.6; // seconds since the last change; >= 1.6 is the calm grey line
	QPointer<QVariantAnimation> run;
};

// A floating list under or above its field (dropdowns, language list): fades and slides 4 px in 160 ms,
// out in 100 ms. Closes on Esc, a click outside or a pick.
class Popup : public QFrame {
	Q_OBJECT
public:
	explicit Popup(QWidget *anchor, bool upward = false);
	void open();
	void close_animated();
	QVBoxLayout *box;
	std::function<void()> closed;

protected:
	void hideEvent(QHideEvent *) override;
	void keyPressEvent(QKeyEvent *) override;

private:
	QPointer<QWidget> anchor;
	bool upward, closing = false;
	QPoint home;
};

// The pages: the new page fades in and rises 12 px in 240 ms; going up the list it comes down from above.
class PageStack : public QStackedWidget {
public:
	using QStackedWidget::QStackedWidget;
	void show_page(int index, bool animated);
};

// "App at save | Most active app | Scene": one highlight slides to the picked part in 200 ms.
class Segmented : public QWidget {
	Q_OBJECT
public:
	explicit Segmented(const QStringList &items, QWidget *parent = nullptr);
	void set_current(int index, bool animated);
	int current() const { return index; }
	int count() const { return (int)labels.size(); }
	void click(int index); // as a user would
	QSize sizeHint() const override;

signals:
	void picked(int index);

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *) override;
	void mouseMoveEvent(QMouseEvent *) override;
	void leaveEvent(QEvent *) override;
	void keyPressEvent(QKeyEvent *) override;

private:
	QStringList labels;
	int index = 0, hover = -1;
	double x = -1; // where the highlight is drawn
	QPointer<QVariantAnimation> slide;
	QRectF part(int i) const;
};

// One line of a popup list: picture or glyph, a title with an optional muted line, a check when current.
class MenuItem : public QAbstractButton {
public:
	MenuItem(const QString &title, const QString &sub = {}, QWidget *parent = nullptr);
	QPixmap picture;
	ushort glyph = 0;
	bool current = false;
	QString sub;
	QSize sizeHint() const override;

protected:
	void paintEvent(QPaintEvent *) override;
	void enterEvent(QEnterEvent *) override;
	void leaveEvent(QEvent *) override;

private:
	bool hover = false;
};

// Lays its widgets out left to right and starts a new line when the next one does not fit (chips).
class FlowLayout : public QLayout {
public:
	explicit FlowLayout(int spacing = 6) { gap = spacing; }
	~FlowLayout() override;
	void addItem(QLayoutItem *item) override { items.push_back(item); }
	int count() const override { return (int)items.size(); }
	QLayoutItem *itemAt(int i) const override { return i >= 0 && i < count() ? items[i] : nullptr; }
	QLayoutItem *takeAt(int i) override;
	Qt::Orientations expandingDirections() const override { return {}; }
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override { return arrange(QRect(0, 0, width, 0), false); }
	void setGeometry(const QRect &rect) override;
	QSize sizeHint() const override { return minimumSize(); }
	QSize minimumSize() const override;

private:
	int arrange(const QRect &rect, bool apply) const;
	std::vector<QLayoutItem *> items;
	int gap;
};

// One 300 ms shake (a taken key, a wrong file name).
void shake(QWidget *widget);

// Unfolds or folds a widget by its height (220 ms in, 160 ms out).
void unfold(QWidget *widget, bool open, std::function<void()> done = {});

// The number roll: `change` runs at once; for 160 ms the old look slides out and the new one comes in, from above
// when `dir` is 1 (the up arrow's side), from below when -1. Nothing moves when the look did not change.
void roll(QWidget *widget, int dir, const std::function<void()> &change);

// A label's text, rolled in when it changes while the window shows it (live captions).
void roll_text(QLabel *label, const QString &text);

// Spin boxes whose number rolls when an arrow, the wheel or a key steps it (typing does not roll).
template <class Base> class RollingSpin : public Base {
public:
	void stepBy(int steps) override
	{
		roll(this->lineEdit(), steps > 0 ? 1 : -1, [this, steps] { Base::stepBy(steps); });
	}
};

} // namespace mr
