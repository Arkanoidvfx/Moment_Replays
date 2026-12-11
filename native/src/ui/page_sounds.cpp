// Sounds: one switch for all of them, the volume, and the four events with their WAV files.
#include "window.h"
#include "kit.h"
#include "parts.h"
#include "texts.h"
#include "obs/plugin.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QSlider>
#include <QVBoxLayout>

namespace mr {

QWidget *SettingsWindow::page_sounds()
{
	Look look = look_of(this);
	QVBoxLayout *body;
	QWidget *page = page_of(T("Sounds"), body);
	const Settings &s = plugin->settings();

	auto *main_card = new Card();
	Row master = make_row(T("Play sounds"), T("When a clip is saved or fails, and when a recording starts or stops"), G_SOUND);
	auto *master_toggle = new ToggleSwitch();
	master_toggle->set_checked_quietly(s.sound_notification_settings);
	master.controls->addWidget(master_toggle);
	connect(master_toggle, &ToggleSwitch::toggled, this, [this](bool on) { commit([&](Settings &next) { next.sound_notification_settings = on; }); });

	Row volume = make_row(T("Volume"), {}, G_BLANK);
	volume.title->setObjectName(QString());
	auto *slider = new QSlider(Qt::Horizontal);
	slider->setRange(0, 20);
	slider->setValue(s.sound_volume / 5);
	slider->setFixedWidth(240);
	slider->setAccessibleName(T("Volume"));
	auto *volume_label = new QLabel(QString("%1 %").arg(s.sound_volume));
	volume_label->setFixedWidth(44);
	volume_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	auto *test = new Button(T("Test"), G_PLAY);
	volume.controls->addWidget(slider);
	volume.controls->addWidget(volume_label);
	volume.controls->addWidget(test);
	connect(slider, &QSlider::valueChanged, this, [this, volume_label](int value) {
		volume_label->setText(QString("%1 %").arg(value * 5));
		commit([&](Settings &next) { next.sound_volume = value * 5; });
	});
	connect(test, &QAbstractButton::clicked, this, [this] { plugin->play_test_sound(); });
	main_card->add(master.widget);
	main_card->add(volume.widget);
	body->addWidget(main_card);

	body->addWidget(page_heading(T("Events")));
	auto *events = new Card();
	struct Event {
		const char *title;
		ushort icon;
		bool Settings::*enabled;
		std::string Settings::*path;
	};
	const Event list[] = {
		{"Clip saved", G_SAVE, &Settings::notify_clips_on_success, &Settings::notify_clips_on_success_path},
		{"Clip failed", G_WARNING, &Settings::notify_clips_on_failure, &Settings::notify_clips_on_failure_path},
		{"Recording started", G_RADIO, &Settings::notify_recording_on_start, &Settings::notify_recording_on_start_path},
		{"Recording stopped", G_STOP, &Settings::notify_recording_on_stop, &Settings::notify_recording_on_stop_path},
	};
	std::vector<QWidget *> dim; // greyed while "Play sounds" is off
	for (auto &event : list) {
		Row row = make_row(T(event.title), {}, event.icon);
		row.sub->setFont(mono_font(12));
		row.sub->setStyleSheet(QString("font-family:'Cascadia Mono',Consolas;font-size:12px;color:%1").arg(look.muted.name()));
		auto show_file = [row](const std::string &path) {
			QFileInfo info(qs(path));
			row.set_sub(info.fileName());
			row.sub->setToolTip(QDir::toNativeSeparators(info.filePath()));
		};
		show_file(s.*event.path);
		auto *play = new Button({}, G_PLAY, Button::Icon);
		play->setToolTip(T("Play"));
		play->setAccessibleName(T("Play"));
		auto *choose = new Button(T("Choose file"));
		auto *toggle = new ToggleSwitch();
		toggle->set_checked_quietly(s.*event.enabled);
		toggle->setAccessibleName(T(event.title));
		row.controls->addWidget(play);
		row.controls->addWidget(choose);
		row.controls->addSpacing(2);
		row.controls->addWidget(toggle);
		events->add(row.widget);
		dim.push_back(row.widget);
		auto enabled = event.enabled;
		auto path = event.path;
		connect(toggle, &ToggleSwitch::toggled, this, [this, enabled](bool on) { commit([&](Settings &next) { next.*enabled = on; }); });
		connect(play, &QAbstractButton::clicked, this, [this, path] { plugin->play_sound_file(plugin->settings().*path); });
		connect(choose, &QAbstractButton::clicked, this, [this, path, show_file] {
			QString chosen = QFileDialog::getOpenFileName(this, {}, qs(plugin->settings().*path), "WAV (*.wav)");
			if (chosen.isEmpty())
				return;
			std::string value = QDir::toNativeSeparators(chosen).toStdString();
			commit([&](Settings &next) { next.*path = value; });
			show_file(value);
		});
	}
	body->addWidget(events);
	body->addWidget(hint_label(T("WAV files only. Mark moment plays a short blip of the Clip saved sound.")));
	body->addStretch(1);

	refreshers.push_back([=, this] {
		if (!on_page(Sounds))
			return;
		bool on = plugin->settings().sound_notification_settings;
		volume.widget->setEnabled(on);
		for (QWidget *row : dim)
			row->setEnabled(on);
	});
	return page;
}

} // namespace mr
