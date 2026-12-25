#pragma once
#include "exporting.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <array>

class ExportDialog final : public QDialog
{
	Q_OBJECT
  public:
	// The usual title is the one a note gets when the field stays empty.
	ExportDialog(QWidget* parent,
				 const ExportOptions& options,
				 const QString& title,
				 const QString& usualTitle,
				 const QString& folder = exportThemeFolder());
	[[nodiscard]] ExportOptions options() const;
	[[nodiscard]] QString title() const;

  private:
	struct Cells
	{
		QPointer<QComboBox> count;
		std::array<QPointer<QLineEdit>, 3> text;
	};
	QWidget* buildPage();
	QWidget* buildStyle(const QString& folder);
	QWidget* buildContents(const QString& usualTitle);
	QWidget* buildCells();
	void fill(const ExportOptions& options);
	void sync();

	ExportOptions initial;
	QPointer<QComboBox> paper, direction, theme;
	QPointer<QDoubleSpinBox> paperWidth, paperHeight, left, top, right, bottom,
	  lineHeight;
	QPointer<QCheckBox> ownFont, numbers, front, contents;
	QPointer<QFontComboBox> font;
	QPointer<QSpinBox> fontSize, depth;
	QPointer<QLineEdit> name, contentsTitle;
	Cells header, footer;
	QPointer<QLabel> problem;
	QPointer<QPushButton> accept;
};
