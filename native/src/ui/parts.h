// Pieces of the settings window that know the plugin: the key field, the scene picker, path and time texts.
#pragma once
#include "kit.h"
#include "core/settings.h"

#include <QComboBox>
#include <QLocale>

namespace mr {

class Plugin;
struct FolderProblem;

QString ago(double wall, const QLocale &locale);
void show_in_folder(const QString &path);
QString folder_problem_text(const FolderProblem &problem);

// A path the way the board shows it: monospace, drive first; `game` (the part after the last separator) is
// highlighted in the accent's light tone, e.g. D:\Shadow Play\OBS\<game>\.
QString path_html(const QString &path, const QString &game, const Look &look, int max_chars = 52);

// Keycaps for one hotkey. Click: "Press keys..." until a key is pressed (Esc cancels). Empty: "+ Key".
// The field never owns the binding: `text` reads it ("Ctrl + F10" or ""), `set` stores a new one.
class KeyField : public QWidget {
	Q_OBJECT
public:
	KeyField(std::function<std::string()> text, std::function<void(const json &)> set, QWidget *parent = nullptr);
	void show_binding();
	void store(const json &bindings); // as if pressed: writes and stops waiting
	bool capturing() const { return waiting; }
	QSize sizeHint() const override;
	// Who already has this combination: their name, or "" when it is free. The field shakes, turns red and
	// keeps waiting; `taken_by` is asked before `set`.
	std::function<QString(const json &binding)> taken_by;
	std::function<void(const json &binding, const QString &holder)> on_taken;

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *) override;
	void keyPressEvent(QKeyEvent *) override;
	void keyReleaseEvent(QKeyEvent *) override;
	void focusOutEvent(QFocusEvent *) override;
	void enterEvent(QEnterEvent *) override;
	void leaveEvent(QEvent *) override;

private:
	std::function<std::string()> read;
	std::function<void(const json &)> write;
	QStringList caps, held;
	QString taken;
	bool waiting = false, hover = false;
	double pulse = 0;
	QPointer<QVariantAnimation> loop;
	void start_capture();
	void stop_capture();
};

// A clip picture with its length in the corner; a video glyph when there is no picture. Clickable.
class Thumb : public QAbstractButton {
public:
	explicit Thumb(QSize size, QWidget *parent = nullptr);
	void set(const QPixmap &picture, double seconds);
	// A new clip: its picture is revealed left to right over the old one in 480 ms.
	void reveal(const QPixmap &picture, double seconds);
	QSize sizeHint() const override { return box; }

protected:
	void paintEvent(QPaintEvent *) override;

private:
	void paint_picture(QPainter &painter, const QPixmap &pixmap, const QRectF &r);
	QSize box;
	QPixmap picture, before;
	double seconds = 0;
	double shown = 1; // how much of the new picture the reveal has uncovered
	QPointer<QVariantAnimation> run;
};

// The clip's length as a line with its marks; 0:00 and the length under the ends.
class MarksBar : public QWidget {
public:
	MarksBar(QWidget *parent = nullptr);
	void set(double seconds, std::vector<double> marks);
	void pop(); // the marks pop in, one after another

protected:
	void paintEvent(QPaintEvent *) override;

private:
	double seconds = 0;
	std::vector<double> marks;
	double popped = 1; // 0..1 over the pop; each mark has its own slice of it
	QPointer<QVariantAnimation> run;
};

// A line of text with small keycaps in it: "Press [F10] to save the last 35 s". `text` holds %k0, %k1... where the
// caps go, `keys` the "Ctrl + F10" texts.
class InlineKeys : public QWidget {
public:
	InlineKeys(QWidget *parent = nullptr);
	void set(const QString &text, const QStringList &keys);
	QSize sizeHint() const override;        // all on one line
	QSize minimumSizeHint() const override; // the widest word or key
	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override; // wraps between words when the line is too long
	bool fits() const; // every line shown and no key or word past the right edge (the window's self-test)

protected:
	void paintEvent(QPaintEvent *) override;
	void resizeEvent(QResizeEvent *) override; // a wrapped line grows the widget: nested layouts keep the one-line height

private:
	struct Piece {
		QString text;
		bool cap;
		double width; // a key's width includes the 4 px after it
	};
	std::vector<Piece> pieces; // words (with the spaces after them) and keys
	int place(double width, std::vector<QPointF> *at) const; // returns the number of lines
};

QString clip_length(double seconds); // 0:35, 1:02:07

// A game's picture and name: its Steam header and store name when Steam installed it, else the program's icon.
struct GameArt {
	QPixmap picture;
	QString name; // empty when not from Steam
	bool header = false; // a wide Steam header, not an icon
};
GameArt game_art(const QString &exe_path);
QString short_path(const QString &path, int max_chars); // "D:\…\last\folders"
// A path in a label, one line, shortened in the middle to what the label's width holds (again on every resize);
// `game` is the highlighted <game> folder after it, `tail` plain text after that. The tooltip has the whole path.
void show_path(QLabel *label, const QString &path, const QString &game = {}, const QString &tail = {});
QPixmap explorer_thumbnail(const QString &path, int width); // cached; empty when Explorer has none

class ScenePicker : public QComboBox {
public:
	using Names = std::vector<std::string> (Plugin::*)() const;
	ScenePicker(Plugin *plugin, Names names, const QString &value);
	bool edited = false;
	void select_name(const QString &value);

protected:
	void showPopup() override;

private:
	Plugin *plugin;
	Names names;
	void load_names();
};

} // namespace mr
