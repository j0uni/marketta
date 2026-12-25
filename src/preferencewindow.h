#pragma once
#include "preferences.h"
#include "translation.h"
#include <QAction>
#include <QDialog>
#include <QPointer>
#include <functional>

struct Theme;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QStackedWidget;

// All settings on one screen. Changes apply at once.
class PreferenceWindow final : public QDialog
{
	Q_OBJECT
  public:
	struct Hooks
	{
		// The menu items of the themes, of which one is checked.
		QList<QPointer<QAction>> themes;
		std::function<void()> shortcuts;
	};
	PreferenceWindow(Hooks hooks, bool persist, QWidget* parent = nullptr);
	void filter(const QString& text);
	void restoreDefaults();
	void setTheme(const Theme& theme);
	void done(int result) override;
	// What is wrong with a line width, address, folder or program, or nothing.
	static QString widthProblem(const QString& text);
	static QString serverProblem(const QString& text);
	static QString folderProblem(const QString& text);
	static QString programProblem(const QString& text);
	static QString imageFolderProblem(const QString& text);

  private:
	using Choices = QList<std::pair<QString, Label>>;
	using Check = QString (*)(const QString&);
	struct Row
	{
		int page = 0;
		int section = -1;
		QWidget* box = nullptr;
		QString words;
		std::function<void()> refresh;
		// Whether another setting makes this one matter.
		std::function<bool(const Preferences&)> matters;
		std::function<void()> commit;
	};
	struct Section
	{
		int page = 0;
		Label name;
		QLabel* title = nullptr;
	};
	void general();
	void editing();
	void markdown();
	void themes();
	void images();
	void search();
	void spelling();
	void shortcuts();

	void page(const Label& name);
	void section(const Label& name);
	Row& add(QWidget* control,
			 const QString& name,
			 const Label& label,
			 const Label& help);
	Row& toggle(bool Preferences::* field,
				const Label& label,
				const Label& help = {});
	Row& number(int Preferences::* field,
				const Label& label,
				int low,
				int high,
				const Label& unit,
				const Label& help = {});
	template<typename T>
	Row& choice(T Preferences::* field,
				const Label& label,
				const QList<std::pair<T, Label>>& choices,
				const Label& help = {});
	Row& font(QString Preferences::* field,
			  const Label& label,
			  const Label& usual);
	Row& text(QString Preferences::* field,
			  const Label& label,
			  const Label& hint,
			  Check check,
			  const Label& help = {},
			  const Label& browse = {});
	Row& names(QStringList Preferences::* field,
			   const Label& label,
			   const Label& help);
	template<typename T>
	void change(T Preferences::* field, const T& value);
	void refresh();
	bool eventFilter(QObject* target, QEvent* event) override;
	void showEvent(QShowEvent* event) override;

	Hooks hooks;
	bool persist;
	QLineEdit* query;
	QListWidget* pages;
	QStackedWidget* stack;
	QLabel* nothing;
	QFormLayout* form = nullptr;
	QList<QFormLayout*> forms;
	QList<Row> rows;
	QList<Section> sections;
	QList<Label> pageNames;
};
