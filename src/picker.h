#pragma once
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <functional>

// A list that narrows while the user types.
class Picker final : public QDialog
{
	Q_OBJECT
  public:
	struct Item
	{
		QString label, detail;
		std::function<void()> run;
		// Found as well, but not shown. The English name of a command.
		QString also = {};
	};
	Picker(QWidget* parent, const QString& hint, QList<Item> items);
	// How well text matches, or a negative number. Letters may be left out.
	static int score(const QString& text, const QString& typed);

  protected:
	bool eventFilter(QObject* target, QEvent* event) override;

  private:
	void refresh();
	void choose();
	QList<Item> items;
	QPointer<QLineEdit> query;
	QPointer<QListWidget> list;
};
